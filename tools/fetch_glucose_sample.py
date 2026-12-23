#!/usr/bin/env python3
"""Locally test LibreLinkUp credentials and fetch the latest shared reading."""

import hashlib
import json
import re
import sys
import urllib.error
import urllib.request
from pathlib import Path


CONFIG = Path(__file__).resolve().parent.parent / "firmware" / "weather_glucose_display" / "config.h"


def config_string(name):
    match = re.search(rf'^\s*#define\s+{name}\s+"([^"]*)"', CONFIG.read_text(), re.M)
    return match.group(1) if match else ""


def request(base, path, headers, body=None):
    data = json.dumps(body).encode() if body is not None else None
    req = urllib.request.Request(base.rstrip("/") + path, data=data, headers=headers)
    try:
        with urllib.request.urlopen(req, timeout=15) as response:
            return json.load(response)
    except urllib.error.HTTPError as exc:
        detail = exc.read(512).decode("utf-8", "replace")
        raise RuntimeError(f"HTTP {exc.code} for {path}: {detail}") from None
    except urllib.error.URLError as exc:
        raise RuntimeError(f"Network/TLS error for {path}: {exc.reason}") from None


def login(base, headers, email, password):
    auth = request(base, "/llu/auth/login", headers,
                   {"email": email, "password": password})
    data = auth.get("data") or {}
    # Accounts may live on a regional host different from api-eu.
    region = data.get("region") if data.get("redirect") else None
    if region:
        region = str(region).lower()
        if not re.fullmatch(r"[a-z0-9-]+", region):
            raise RuntimeError("API returned an invalid regional redirect.")
        base = f"https://api-{region}.libreview.io"
        print(f"API requested regional host: {base}")
        auth = request(base, "/llu/auth/login", headers,
                       {"email": email, "password": password})
        data = auth.get("data") or {}
    if auth.get("status") != 0:
        error = auth.get("error") or {}
        raise RuntimeError(f"Login rejected (API status {auth.get('status')}; error code {error.get('code', 'unknown')}).")
    token = data.get("authTicket", {}).get("token")
    user_id = data.get("user", {}).get("id")
    if not token or not user_id:
        step = (data.get("step") or {}).get("type")
        if step:
            raise RuntimeError(f"Login requires an account action: {step}. Complete it in the LibreLinkUp app.")
        raise RuntimeError(
            "Login response is missing authTicket/user.id "
            f"(API status {auth.get('status')}; top-level fields {sorted(auth.keys())}; "
            f"data fields {sorted(data.keys())})."
        )
    return base, token, user_id


def main():
    email = config_string("LIBRELINKUP_EMAIL")
    password = config_string("LIBRELINKUP_PASSWORD")
    base = config_string("LIBRELINKUP_BASE_URL")
    if not email or not password or not base:
        raise RuntimeError("Fill LIBRELINKUP_EMAIL, LIBRELINKUP_PASSWORD, and LIBRELINKUP_BASE_URL in config.h first.")

    headers = {
        "Content-Type": "application/json",
        "Accept-Encoding": "identity",
        "Product": "llu.android",
        "Version": "4.16.0",
    }
    print(f"API host: {base}")
    base, token, user_id = login(base, headers, email, password)

    headers["Authorization"] = f"Bearer {token}"
    headers["Account-Id"] = hashlib.sha256(user_id.encode()).hexdigest()
    connections = request(base, "/llu/connections", headers)
    if connections.get("status") != 0:
        raise RuntimeError(f"Connection lookup failed (API status {connections.get('status')}).")
    patients = connections.get("data") or []
    if not patients:
        raise RuntimeError("Login worked, but this LibreLinkUp account has no patient connections.")

    print(f"Login succeeded; found {len(patients)} connection(s).")
    for index, patient in enumerate(patients, 1):
        name = " ".join(filter(None, [patient.get("firstName"), patient.get("lastName")])) or "unnamed"
        patient_id = patient.get("patientId")
        print(f"[{index}] {name}")
        if not patient_id:
            print("    Missing patientId in connection response.")
            continue
        graph = request(base, f"/llu/connections/{patient_id}/graph", headers)
        connection = graph.get("data", {}).get("connection", {})
        reading = connection.get("glucoseMeasurement") or {}
        value = reading.get("Value")
        if graph.get("status") != 0 or value is None:
            print("    No current glucoseMeasurement in graph response.")
            continue
        mgdl = reading.get("ValueInMgPerDl")
        if mgdl is not None and float(mgdl) > 0:
            mmoll = float(mgdl) / 18.0
            units = "ValueInMgPerDl"
        elif reading.get("GlucoseUnits") == 1:
            mmoll = float(value) / 18.0
            units = "Value (mg/dL)"
        elif reading.get("GlucoseUnits") == 0:
            mmoll = float(value)
            units = "Value (mmol/L)"
        else:
            raise RuntimeError("Reading has an unknown GlucoseUnits value; refusing to guess its unit.")
        print(f"    {mmoll:.1f} mmol/L (from {units}); trend arrow {reading.get('TrendArrow', '?')}; timestamp {reading.get('Timestamp', '?')}")


if __name__ == "__main__":
    try:
        main()
    except (RuntimeError, OSError, json.JSONDecodeError) as error:
        print(f"LibreLinkUp check failed: {error}", file=sys.stderr)
        sys.exit(1)
