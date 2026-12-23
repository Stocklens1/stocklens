// Linux command-line entry for the training loop (no Windows headers).
// The Windows app keeps its own entry point in ui.cpp.
#include "core.h"

#include <cstdio>
#include <string>
#include <vector>

int main(int argc, char** argv) {
    std::vector<std::string> args;
    args.push_back("StockLens");
    for (int i = 1; i < argc; ++i) args.push_back(argv[i]);
    if (args.size() < 2) {
        std::printf("Usage: sl_train --train-loop [--hours 15] [--out marathon] [--dir data] "
                    "[--reset] [--finalize] [--max-cands N]\n");
        return 2;
    }
    if (args[1] == "--train-loop") return sl::cli_train_loop(args);
    std::printf("This Linux build only runs --train-loop.\n");
    return 2;
}
