# Hydro Master Specification

## 1. Project
- New project root: /storage/emulated/0/Hydro
- Android and Termux development target
- Preserve the previously designed Hydro Studio UI.

## 2. Official Packages
Syntax:
    import pkg official "draw"

- Imports must be at the top of a file.
- Duplicate package imports in one file are forbidden.
- Different files may import the same package.
- Official package commands are globally accessible after import.
- Package instances can be named, e.g. draw(texture).
- Matching instance names share the same instance.

Initial packages:
- draw: 2D games and UI.
- programs: performance-oriented programming and 3D support.
- memory: persistent data management.

## 3. Instance Communication
- pull() retrieves data from another instance.
- imp imports another source file.

## 4. Source File Import
- imp executes the imported file immediately.
- Duplicate imports in one file cause Sync Error before execution.
- Circular imports are allowed.
- A file already loading or loaded is skipped on repeated import.
- Runtime errors in imported files are reported, while the main file continues.
- Errors include file, line and full import trace.
- Relative and absolute paths are supported.

## 5. Runtime Support
Languages planned:
- Lua (.lua)
- Luau (.luau)
- Python (.py)
- C# (.cs)
- C++ (.cpp)
- C (.c)
- HTML (.html)
- JavaScript (.js)
- Hydro (.hydro)
- Assembly (.asm)
- Rust (.rs)

Runtime import example:
    import pkg "python"

A language's files become selectable only after its Runtime is installed.

Unsupported files:
- Warn before importing or adding files.
- Unexpected unsupported files are moved to Quarantine.
- Quarantined files cannot execute.

Runtime installation:
- Runtime Manager in Hydro Studio.
- Hydro import command.
- Device-level and project-level installations.
- Multiple versions supported, with one default version.
- Version conflicts require user selection.
- Remember the selected Runtime in project settings.
- Offer installation if a required version is missing.
- Notify before Runtime updates and check compatibility.
- Runtime checks occur when a problem is detected.

## 6. Dependency Manager
- One central Hydro Dependency Manager.
- Manages dependencies for all supported languages.
- Detailed dependency resolution and conflict rules remain to be designed.

## 7. Error Handling
- Sync errors prevent execution.
- Runtime errors show detailed diagnostics.
- Imported-file runtime errors do not automatically stop the main file.

## 8. Pending Design Decisions
- Exact Hydro language grammar and syntax.
- Compiler and Runtime architecture.
- Package conflict and lifecycle rules.
- pull() data access syntax and permissions.
- Runtime adapter specifications for each language.
- Dependency resolution, isolation and version locking.
- Quarantine review and restore workflow.
- Hydro Studio UI integration.
- Security and permission model.
