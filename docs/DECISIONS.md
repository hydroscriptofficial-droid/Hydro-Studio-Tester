# Confirmed Design Decisions

1. Official packages use global commands.
2. Official packages can have named instances.
3. Same instance names connect across files.
4. Different instances are isolated unless explicitly connected.
5. pull() retrieves data.
6. imp imports and immediately executes a file.
7. Duplicate imp in one file is a Sync Error.
8. Circular imports are allowed with loading-state detection.
9. Imported runtime errors do not stop the main file.
10. Show full Import Trace.
11. Relative and absolute import paths are supported.
12. External language files require their Runtime.
13. Unexpected unsupported files go to Quarantine.
14. Runtime Manager and Hydro commands can install runtimes.
15. Runtime updates require compatibility warning and user approval.
16. Multiple Runtime versions are supported.
17. Runtime selection is remembered per project.
18. Device and project Runtime conflicts require user selection.
19. Missing required Runtime can be installed on request.
20. Runtime checks are triggered when problems are detected.
21. One central Dependency Manager handles all languages.
