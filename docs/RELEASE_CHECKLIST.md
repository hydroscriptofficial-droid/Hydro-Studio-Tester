# Hydro Studio Tester Release Checklist

This checklist must be completed before publishing a wider Tester Release.

## Repository integrity
- [x] Private GitHub repository created.
- [x] Main project source snapshot pushed.
- [x] Android Website App source snapshot included.
- [ ] Verify a fresh clone contains all required source files.
- [ ] Review nested repository references and document their purpose.
- [ ] Review all tracked files for secrets, personal data and generated artifacts.

## Runtime
- [x] Runtime v0.7.1 installation reported successful by project owner.
- [x] Runtime self-test reported PASS for 10 feature groups plus regression.
- [ ] Verify build from a clean checkout.
- [ ] Verify all regression tests from a clean environment.
- [ ] Document exact dependencies and build commands.
- [ ] Verify error handling and timeout behavior.

## Studio
- [x] Studio launch reported successful by project owner.
- [ ] Verify Run and Test from a clean checkout.
- [ ] Verify Runtime bridge success and failure responses.
- [ ] Verify Stop and timeout behavior.
- [ ] Implement or clearly disable unfinished controls.
- [ ] Verify file open/save and multi-tab behavior.
- [ ] Verify terminal behavior and error display.

## Draw package
- [x] Draw package v0.1.0 installation checks reported successful.
- [ ] Verify a complete example renders correctly in Studio.
- [ ] Verify resize, clear, drawing and repeated rendering.
- [ ] Document supported drawing APIs and limitations.

## Android application
- [ ] Verify Gradle build from a clean checkout.
- [ ] Verify APK installation on a test device.
- [ ] Verify app launch and WebView asset loading.
- [ ] Document Android requirements and permissions.
- [ ] Confirm the app does not expose unintended network services.

## Tester operations
- [x] Tester guide added.
- [x] Bug report form added.
- [ ] Verify issue forms in GitHub.
- [ ] Provide reproducible installation instructions.
- [ ] Complete a test round and review reported bugs.

## Release decision

**Current decision: NOT READY FOR WIDER TESTER RELEASE.**

Do not create a Stable release or distribute an official APK until all blocking checks above have been reviewed and verified.
