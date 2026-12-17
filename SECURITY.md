# Security Policy

## Supported Versions

Security fixes are developed and published on the `master` branch only. No
backports or fixes to release branches or older releases are promised.

| Version / Branch | Supported |
| --- | --- |
| `master` | :white_check_mark: |
| Release branches and older releases | :x: |

## Reporting a Vulnerability

Please do **not** report security vulnerabilities through public GitHub
issues, pull requests, or discussions.

Use GitHub's private vulnerability reporting:

https://github.com/davidmoreno/onion/security/advisories/new

You can also open the repository's Security tab:

https://github.com/davidmoreno/onion/security

If GitHub private vulnerability reporting is unavailable, you may contact the
maintainer directly at dmoreno@coralbits.com.

Please include as much of the following as possible:

- Affected version, branch, or commit.
- Description of the vulnerability and its impact.
- Steps to reproduce, including a minimal proof of concept if possible.
- Any known mitigations or suggested fix.

## Disclosure

This is a best-effort, volunteer-maintained project. We ask reporters to give
us a reasonable opportunity to investigate and fix an issue before public
disclosure.

Once a fix is ready, it is published as a normal commit on `master`, usually
together with a regression test. That commit and its regression test will make
the bug and its trigger public. Reporters are normally credited in the commit
message unless they request otherwise. There is no separate embargo period or
private distribution of fixes.
