// Standalone `--print-launch-env` / `--print-launch-config` tool for the asset-free tests: the same
// aqua::settings::launchEnvMain the product binary runs, without the game.
#include "aqua_settings.h"

int main(int argc, char **argv)
{
    return aqua::settings::launchEnvMain(argc, argv);
}
