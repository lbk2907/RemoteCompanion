Mbed TLS 3.6.4: the encrypted connection to the server.

These are the release's own files, unchanged: CMakeLists.txt, LICENSE, include, library, 3rdparty, and what the first
one asks for besides them, which is the CMakeLists.txt of framework and of pkgconfig, and its settings check:
config.py and framework_scripts_path.py in scripts, and __init__.py and config_common.py in
framework\scripts\mbedtls_framework.
Its tests, example programs, documents, Makefiles and .gitignore files are left out. It is under the Apache License
2.0 or the GPL 2.0 or later, whichever you choose; both are in LICENSE.

Where it is from: https://github.com/Mbed-TLS/mbedtls/releases/tag/mbedtls-3.6.4

To update it: download the new release's own archive, not the "Source code" one, which lacks some files. Then
replace the files above with the ones in it.
