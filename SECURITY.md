# Security and local provisioning

Durin is designed to keep Wi-Fi credentials, upload keys, cluster PMKs/LMKs,
NVS dumps, and raw wardrive data out of source control.

The public source intentionally has empty upload/Wi-Fi defaults. Provision a
device locally through the ADV settings screen, trusted USB maintenance
commands, or SD files. Do not replace the empty constants with real values and
do not commit configuration backups, `.bin` images, raw CSV captures, or logs.

If a credential has ever been committed, pasted into a chat, or included in a
firmware image, revoke or rotate it before publishing. Public issues and pull
requests should redact SSIDs, GPS coordinates, MAC addresses, API responses,
and device-specific identifiers unless they are synthetic test data.
