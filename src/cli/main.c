#include "argtable3.h"
#include "commands.h"

#include <stdio.h>
#include <string.h>

#ifndef MINSCAN_VERSION
#define MINSCAN_VERSION "unknown"
#endif

int main(int argc, char **argv)
{
    unsigned major = 0, minor = 0, patch = 0;

    (void)sscanf(MINSCAN_VERSION, "%u.%u.%u", &major, &minor, &patch);

    arg_set_module_name("minscan");
    arg_set_module_version((int)major, (int)minor, (int)patch, "");

    arg_cmd_init();
    arg_cmd_register("help", cmd_help, "output usage information", nullptr);
    arg_cmd_register("probe", cmd_probe, "probe the scanner", nullptr);
    arg_cmd_register("scan", cmd_scan, "acquire a frame", nullptr);
    arg_cmd_register("focus", cmd_focus, "focus sweep", nullptr);
    arg_cmd_register("eject", cmd_eject, "eject carrier", nullptr);

    arg_dstr_t res = arg_dstr_create();

    if (argc < 2)
    {
        arg_make_get_help_msg(res);
        printf("%s", arg_dstr_cstr(res));
        arg_dstr_destroy(res);
        arg_cmd_uninit();
        return 2;
    }

    if ((strcmp(argv[1], "--version") == 0) || (strcmp(argv[1], "-V") == 0))
    {
        printf("minscan %s\n", MINSCAN_VERSION);
        arg_dstr_destroy(res);
        arg_cmd_uninit();
        return 0;
    }

    if (arg_cmd_info(argv[1]) == nullptr)
    {
        fprintf(stderr, "unknown command: %s\n", argv[1]);
        arg_dstr_destroy(res);
        arg_cmd_uninit();
        return 2;
    }

    int rc = arg_cmd_dispatch(argv[1], argc - 1, argv + 1, res);
    printf("%s", arg_dstr_cstr(res));
    arg_dstr_destroy(res);
    arg_cmd_uninit();
    return rc;
}
