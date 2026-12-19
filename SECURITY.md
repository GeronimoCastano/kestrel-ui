# Security

Kestrel UI runs native apps and packages them for several platforms. A report
can cover an out-of-bounds read or write in the engine, a parser or image
decoder, a path traversal in an asset loader, the network stack, the Android or
iOS shells, the package scripts or the documentation tooling.

## Supported versions

The latest `1.0.x` release gets security fixes. Older releases do not.

## Reporting

Report privately through a
[GitHub security advisory](https://github.com/GeronimoCastano/kestrel-ui/security/advisories/new).
Do not open a public issue.

Include the version, platform, the smallest program or file that reproduces the
problem, and what happened. If the problem involves a downloaded asset, say
where it came from. Do not attach secrets or personal data.

## What happens next

The maintainer reads reports as they arrive and aims to reply within a week.
Fixes ship in the next patch release and the advisory names the version that
fixes it. There is no bug bounty.

## Scope

In scope: the C engine and its public ABI, the Kestrel framework, the platform
shells, the packaging scripts, the Live Preview host and the documentation
tooling.

Out of scope: bugs in third-party libraries that are already public and
fixed upstream; programs a user wrote and chose to run with unsafe code.
