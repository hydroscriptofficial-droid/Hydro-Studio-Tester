# Hydro Studio Tester Guide

## 1. Purpose

This repository is an internal pre-release testing snapshot of Hydro Studio and Hydro Runtime.

It is intended to collect reproducible bug reports and verify functionality before a wider tester release.

## 2. Important status

This is source code, not a ready-to-install APK package.

The project does not yet provide a verified clean-device installation procedure in this repository. Obtain the current setup instructions from the project maintainer before attempting installation.

Do not assume that every visible Studio control is implemented.

## 3. Current known behavior

The project owner has reported:
- Hydro Runtime v0.7.1 installed successfully on their Android/Termux device.
- Runtime self-test passed 10 feature groups plus regression.
- Draw package v0.1.0 installation checks passed.
- Studio opened, and Run, Test, Help and Output were reported functional.
- Other Studio controls still need implementation or verification.

These results do not guarantee the same behavior on other devices.

## 4. Suggested test checklist

After receiving verified setup instructions, test the following:

- [ ] Studio launches without an error.
- [ ] Existing Hydro example opens.
- [ ] Run executes a simple valid Hydro program.
- [ ] Output displays the program result.
- [ ] Test reports the result clearly.
- [ ] Invalid syntax produces a useful error.
- [ ] Terminal opens and accepts input.
- [ ] Draw example runs without crashing.
- [ ] Stop or timeout behavior does not leave the Studio unusable.
- [ ] Reopening Studio does not lose files unexpectedly.

Do not mark a test as passed unless you actually performed it.

## 5. Bug reporting

Use the Bug Report issue form and include:
- Device model.
- Android version.
- Hydro Runtime version, if available.
- Exact steps to reproduce.
- Expected behavior.
- Actual behavior.
- Relevant error output, with secrets and personal information removed.

A screenshot or short screen recording may help when the problem is visual.

## 6. Safety and privacy

- This is a private pre-release repository. Do not redistribute its contents without permission.
- Never include GitHub tokens, passwords, private keys or account credentials in an issue.
- Remove personal paths, usernames and private data from logs before sharing.
- Do not run scripts that expose a development server to a public network unless the maintainer has explicitly reviewed the security configuration.

## 7. Test result labels

Use only:
- PASS — tested and works as expected.
- FAIL — tested and does not work as expected.
- BLOCKED — could not test because setup or a dependency is missing.
- NOT TESTED — not attempted.
