# Security & Licensing Policy

## Reporting Security Issues

If you discover a security vulnerability, memory safety bug, or crash in CR1M Pro Mod:

* Please report it privately to **[support@cr1m.net](mailto:support@cr1m.net)** with reproduction steps rather than opening a public issue.

## Official Downloads & Binary Verification

* **Only One Official Source:** Official prebuilt binaries are distributed **exclusively** through **[https://cr1m.net](https://cr1m.net)**.
* **Unofficial Mirrors Are Untrusted:** Any compiled executable shared on GitHub Releases, third party websites, Discord servers, or Telegram channels is unofficial, unauthorized under the [CR1M Source Available License v1.0](LICENSE), and untrusted.
* **How to Verify Your Download:**
  1. Compute the `SHA-256` hash of `CR1M Pro.exe` using `Get-FileHash "CR1M Pro.exe"` (PowerShell) or `certutil -hashfile "CR1M Pro.exe" SHA256` (Command Prompt).
  2. Confirm that the hash matches both the official checksum published on **[https://cr1m.net](https://cr1m.net)** and the corresponding public **GitHub Actions** reproducible build log for that release tag (latest: `v2.7.0`).
* **Built In Update Verification:** Official OTA updates (desktop Update button or `U` + `ENTER` in Classic CMD mode) independently verify the RSA 2048 release manifest signature, exact byte length, PE64 header, and Windows CNG `SHA-256` digest before replacing the executable.

## Licensing & Copyright Enforcement

* To report unauthorized redistribution of compiled binaries or modified forks, email **[support@cr1m.net](mailto:support@cr1m.net)**.
