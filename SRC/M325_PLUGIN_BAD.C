/*
 * M325 incompatible plugin fixture. The host must reject ABI 999 before
 * calling init.
 */
#include "PLUGIN_ABI.H"

static int bad_init(const ovms_plugin_host_api *api)
{
    (void)api;
    return 1;
}

const ovms_plugin_manifest OVMS_PLUGIN_MANIFEST = {
    999U,
    sizeof(ovms_plugin_manifest),
    "badabi",
    "1.0.0",
    "Incompatible ABI fixture",
    bad_init,
    NULL
};
