#include "proxy.h"

void init_server_socket(int port, int *listen_fd) {
    // Create TCP socket for listening
    *listen_fd = socket(AF_INET, SOCK_STREAM, 0);
    if (*listen_fd < 0) {
        perror("socket");
        exit(EXIT_FAILURE);
    }

    // Enable socket address reuse to avoid "Address already in use" errors
    int reuse = 1;
    if (setsockopt(*listen_fd, SOL_SOCKET, SO_REUSEADDR, &reuse, sizeof(reuse)) < 0) {
        perror("setsockopt");
        exit(EXIT_FAILURE);
    }

    // Configure server address structure
    struct sockaddr_in addr = {0};
    addr.sin_family = AF_INET;  // IPv4
    addr.sin_addr.s_addr = INADDR_ANY;  // Listen on all available interfaces
    addr.sin_port = htons(port);  // Set listening port

    // Bind socket to specified address and port
    if (bind(*listen_fd, (struct sockaddr*)&addr, sizeof(addr)) < 0) {
        perror("bind");
        close(*listen_fd);
        exit(EXIT_FAILURE);
    }

    // Start listening for incoming connections
    if (listen(*listen_fd, SOMAXCONN) < 0) {
        perror("listen");
        close(*listen_fd);
        exit(EXIT_FAILURE);
    }
}

void handle_simple_proxy(int port) {
    int listen_fd;
    init_server_socket(port, &listen_fd);

    printf("Proxy listening on port %d\n", port);

    // loop, accept and handle client connections
    while (1) {
        int client_fd = accept(listen_fd, NULL, NULL);
        if (client_fd < 0) {
            perror("accept");
            continue;
        }
        
        char buffer[BUFFER_SIZE] = {0};
        int total_read = 0;
        
        // Read the HTTP request headers
        while (total_read < BUFFER_SIZE - 1) {
            int n = recv(client_fd, buffer + total_read, BUFFER_SIZE - total_read - 1, 0);
            if (n <= 0) break;
            
            total_read += n;
            buffer[total_read] = '\0';
            
            if (strstr(buffer, "\r\n\r\n")) break;
        }

        if (total_read == 0) {
            close(client_fd);
            continue;
        }

        // Parse the request line and headers
        char method[16] = {0};
        char uri[1024] = {0};
        char version[16] = {0};
        char host[256] = {0};
        
        // Get the first line
        char *saveptr;
        char *line = strtok_r(buffer, "\r\n", &saveptr);
        if (!line || sscanf(line, "%15s %1023s %15s", method, uri, version) != 3) {
            close(client_fd);
            continue;
        }

        // Only handle GET requests
        if (strcmp(method, "GET") != 0) {
            close(client_fd);
            continue;
        }

        // Find Host header
        while ((line = strtok_r(NULL, "\r\n", &saveptr))) {
            if (strncasecmp(line, "Host: ", 6) == 0) {
                strncpy(host, line + 6, sizeof(host) - 1);
                break;
            }
        }

        if (host[0] == '\0') {
            close(client_fd);
            continue;
        }

        // Extract path from URI
        char path[1024] = {0};
        if (strstr(uri, "http://") == uri) {
            char *path_start = strchr(uri + 7, '/');
            if (path_start) {
                strncpy(path, path_start, sizeof(path) - 1);
            } else {
                strcpy(path, "/");
            }
        } else {
            strncpy(path, uri, sizeof(path) - 1);
        }

        // Print log
        printf("GETting http://%s%s\n", host, path);
        fflush(stdout);

        // Connect to target server
        struct hostent *target = gethostbyname(host);
        if (!target) {
            close(client_fd);
            continue;
        }

        // Create socket for connecting to target server
        int target_fd = socket(AF_INET, SOCK_STREAM, 0);
        if (target_fd < 0) {
            close(client_fd);
            continue;
        }

        // Configure target server address structure
        struct sockaddr_in target_addr = {0};
        target_addr.sin_family = AF_INET;         // Use IPv4
        target_addr.sin_port = htons(80);         // Connect to HTTP port 80
        // Copy resolved IP address into the address structure
        memcpy(&target_addr.sin_addr, target->h_addr, target->h_length);

        // Establish connection to target server
        if (connect(target_fd, (struct sockaddr*)&target_addr, sizeof(target_addr)) < 0) {
            close(target_fd);
            close(client_fd);
            continue;
        }

        // Construct HTTP request to send to target server
        char request[BUFFER_SIZE];
        snprintf(request, BUFFER_SIZE,
                "GET %s HTTP/1.1\r\n"          // Request line with path
                "Host: %s\r\n"                 // Required Host header
                "Connection: close\r\n"        // Close connection after response
                "User-Agent: Mozilla/5.0\r\n"  // Identify client type
                "Accept: */*\r\n\r\n",         // Accept any response type and empty line
                path, host);

        // Send the complete HTTP request to target server
        // Loop until entire request is sent, handling partial sends
        int total_sent = 0;
        int request_len = strlen(request);
        while (total_sent < request_len) {
            int n = send(target_fd, request + total_sent, request_len - total_sent, 0);
            if (n <= 0) {  // Error or connection closed
                close(target_fd);
                close(client_fd);
                goto next_request;
            }
            total_sent += n;
        }

        // Forward target server's response back to client
        // Read response in chunks and send each chunk to client
        while (1) {
            int n = recv(target_fd, buffer, BUFFER_SIZE, 0);
            if (n <= 0) break;  // Connection closed or error
        
            // Ensure entire chunk is sent to client
            total_sent = 0;
            while (total_sent < n) {
                int sent = send(client_fd, buffer + total_sent, n - total_sent, 0);
                if (sent <= 0) goto next_request;  // Error sending to client
                total_sent += sent;
            }
        }

        next_request:
        // Clean up connections before handling next request
            close(target_fd);
            close(client_fd);

    }

    // Cleanup - close listening socket
    close(listen_fd);
}