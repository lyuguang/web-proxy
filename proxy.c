#include "proxy.h"

int main(int argc, char *argv[]) {
    int port = DEFAULT_PORT;
    int stage = 1;  // set the start stage is stage 1

    for (int i = 1; i < argc; i++) {
        if (strcmp(argv[i], "-p") == 0 && i + 1 < argc) {
            port = atoi(argv[i + 1]);
            i++;
        } else if (strcmp(argv[i], "-s") == 0 && i + 1 < argc) {
            stage = atoi(argv[i + 1]);
            i++;
        }
    }

    // chose stage
    switch (stage) {
        case 1:
            handle_simple_proxy(port);
            break;
        case 2:
            handle_naive_caching(port);
            break;
        case 3:
            handle_valid_caching(port);
            break;
        case 4:
            handle_expiration(port);
            break;
        case 5:
            handle_check_update(port);
            break;
        default:
            fprintf(stderr, "Invalid stage number\n");
            return EXIT_FAILURE;
    }

    return 0;
}