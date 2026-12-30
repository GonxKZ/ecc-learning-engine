# Security

## Reporting a vulnerability

Use the [private form of GitHub](https://github.com/GonxKZ/ecc-learning-engine/security/advisories/new), which only the maintainers of the project can read. Do not open an issue, because everybody can.

Say what happens, with the smallest program or file that shows it, and which commit or version, compiler and system it is.

## What is a vulnerability here

ECScope is a library. It runs with the permissions of the program that uses it, and trusts that program. These are vulnerabilities:

- Data that comes from outside, such as a file that ECScope reads, makes it use memory that is not its own.
- Somebody can change what the others download: the workflows, the dependencies or the packages of a version.

Any other error, even if it ends the program, is a bug and goes in an [issue](https://github.com/GonxKZ/ecc-learning-engine/issues). The [README](README.md#known-problems) has the ones that are already known.

## Versions

The fixes go to `main` and to the next version. The previous ones do not receive them.
