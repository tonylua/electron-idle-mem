#include <node_api.h>
#include <windows.h>
#include <tlhelp32.h>

#pragma comment(lib, "psapi.lib")

#define RETURN_ERR(env, msg) \
  { napi_throw_error(env, NULL, msg); return NULL; }

// Convert napi value → wchar*
static wchar_t* utf8_to_wchar(napi_env env, napi_value str) {
    size_t len;
    napi_get_value_string_utf8(env, str, NULL, 0, &len);

    char* buf = (char*)malloc(len + 1);
    napi_get_value_string_utf8(env, str, buf, len + 1, &len);

    int wlen = MultiByteToWideChar(CP_UTF8, 0, buf, len, NULL, 0);
    wchar_t* wbuf = (wchar_t*)malloc((wlen + 1) * sizeof(wchar_t));
    MultiByteToWideChar(CP_UTF8, 0, buf, len, wbuf, wlen);
    wbuf[wlen] = 0;

    free(buf);
    return wbuf;
}

static napi_value clearWorkingSet(napi_env env, napi_callback_info info) {
    size_t argc = 1;
    napi_value argv[1];
    napi_get_cb_info(env, info, &argc, argv, NULL, NULL);

    if (argc < 1) RETURN_ERR(env, "Array of exe names required");

    bool is_array;
    napi_is_array(env, argv[0], &is_array);
    if (!is_array) RETURN_ERR(env, "Argument must be an array");

    uint32_t arr_len;
    napi_get_array_length(env, argv[0], &arr_len);

    // convert array to wchar list
    wchar_t** exe_list = (wchar_t**)malloc(arr_len * sizeof(wchar_t*));
    for (uint32_t i = 0; i < arr_len; i++) {
        napi_value element;
        napi_get_element(env, argv[0], i, &element);
        exe_list[i] = utf8_to_wchar(env, element);
    }

    // snapshot processes
    HANDLE snap = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);

    PROCESSENTRY32W pe;
    pe.dwSize = sizeof(pe);

    napi_value result_array;
    napi_create_array(env, &result_array);
    uint32_t out_i = 0;

    BOOL ok = Process32FirstW(snap, &pe);
    while (ok) {
        for (uint32_t i = 0; i < arr_len; i++) {
            if (wcsstr(_wcslwr(_wcsdup(pe.szExeFile)), _wcslwr(_wcsdup(exe_list[i])))) {
                HANDLE h = OpenProcess(PROCESS_QUERY_INFORMATION | PROCESS_SET_QUOTA, FALSE, pe.th32ProcessID);

                napi_value item;
                napi_create_object(env, &item);

                napi_value pid;
                napi_create_uint32(env, pe.th32ProcessID, &pid);
                napi_set_named_property(env, item, "pid", pid);

                // exe name UTF-8
                char utf8buf[260];
                WideCharToMultiByte(CP_UTF8, 0, pe.szExeFile, -1, utf8buf, sizeof(utf8buf), NULL, NULL);
                napi_value exe;
                napi_create_string_utf8(env, utf8buf, NAPI_AUTO_LENGTH, &exe);
                napi_set_named_property(env, item, "exe", exe);

                BOOL success = FALSE;
                DWORD err = 0;

                if (h) {
                    success = EmptyWorkingSet(h);
                    if (!success) err = GetLastError();
                    CloseHandle(h);
                } else {
                    err = GetLastError();
                }

                napi_value n_success, n_err;
                napi_get_boolean(env, success, &n_success);
                napi_create_uint32(env, err, &n_err);

                napi_set_named_property(env, item, "success", n_success);
                napi_set_named_property(env, item, "error", n_err);

                napi_set_element(env, result_array, out_i++, item);
            }
        }
        ok = Process32NextW(snap, &pe);
    }

    CloseHandle(snap);

    return result_array;
}

NAPI_MODULE_INIT() {
    napi_value fn;
    napi_create_function(env, NULL, 0, clearWorkingSet, NULL, &fn);
    napi_set_named_property(env, exports, "clearWorkingSet", fn);
    return exports;
}
