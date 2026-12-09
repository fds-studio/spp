# Security Policy

## Supported Versions

| Version | State |
| ------- | ----- |
| v1.2.x.x | Full support |
| v1.1.x.x | End-of-life |
| v1.0.x.x | End-of-life |

## Reporting a Vulnerability

**Please do not report security vulnerabilities through public GitHub issues.**

If you discover a security issue (such as a memory safety bug in `sppc`, arbitrary code execution during compilation, or a vulnerability in the standard libraries), please report it privately:

1. **GitHub Private Vulnerability Reporting:** Go to the **Security** tab of this repository and click **"Report a vulnerability"** (recommended).
2. **Direct Contact:** Alternatively, email the maintainer directly at **f35clt2@gmail.com**.

It is recommended to use GitHub Reporting, as I am not checking my emails frequently.

### What to Include
* A clear description of the vulnerability and its potential impact.
* A minimal `.spp` snippet or input file that reproduces the issue.
* Your environment details (OS, `gcc` or `clang` version, and `sppc` version or commit).

You can expect an initial response within **15 days**. Once a fix is verified on `dev`, a patch release will be published to `main` and credited to you (unless you prefer to remain anonymous).