// SPDX-License-Identifier: GPL-3.0-or-later
// Isolated runner for the two signed converters. No python CLI or user search paths.
#define PY_SSIZE_T_CLEAN
#include <Python.h>
#include <mach-o/dyld.h>
#include <limits.h>
#include <string.h>
#include <stdlib.h>

static void check(PyStatus status) {
    if (PyStatus_Exception(status)) Py_ExitStatusException(status);
}

int main(int argc, char **argv) {
    if (argc != 5 || (strcmp(argv[1],"ce") && strcmp(argv[1],"bfv"))) return 2;
    char path[PATH_MAX], resolved[PATH_MAX];
    uint32_t size = sizeof(path);
    if (_NSGetExecutablePath(path, &size) || !realpath(path, resolved)) return 1;
    argv[0] = resolved;
    PyPreConfig pre;
    PyPreConfig_InitIsolatedConfig(&pre);
    pre.utf8_mode = 1;
    check(Py_PreInitialize(&pre));
    PyConfig config;
    PyConfig_InitIsolatedConfig(&config);
    config.site_import = 0;
    config.write_bytecode = 0;
    config.parse_argv = 0;
    config.buffered_stdio = 0;
    config.module_search_paths_set = 1;
    check(PyConfig_SetBytesArgv(&config, argc, argv));
    check(PyConfig_SetBytesString(&config, &config.executable, resolved));
    char *end = strrchr(resolved, '/');
    if (!end) return 1;
    *end = 0;
    const char *resources[] = {"Python/stdlib.zip", "Import"};
    for (int i = 0; i < 2; ++i) {
        if (snprintf(path, sizeof(path), "%s/../Resources/%s", resolved, resources[i]) >= (int)sizeof(path)) return 1;
        wchar_t *p = Py_DecodeLocale(path, NULL);
        if (!p) return 1;
        check(PyWideStringList_Append(&config.module_search_paths, p));
        PyMem_RawFree(p);
    }
    check(Py_InitializeFromConfig(&config));
    PyConfig_Clear(&config);
    int rc = PyRun_SimpleString("import sys\nsys._openbf42_import=True\nfrom game_import import convert\nconvert()");
    return Py_FinalizeEx() < 0 || rc != 0;
}
