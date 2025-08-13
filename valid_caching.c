#include "proxy.h"

static CacheEntry cache[CACHE_SIZE];

// Check if the method is cacheable
int is_cacheable_method(const char *method) {
    return (strcmp(method, "GET") == 0 || strcmp(method, "HEAD") == 0);
}

// Check the Cache-Control header
int should_not_cache(const char *headers) {
    const char *cache_control = strcasestr(headers, "\r\nCache-Control:");
    if (!cache_control) return 0;

    if (strcasestr(cache_control, "private") || strcasestr(cache_control, "no-store") ||
        strcasestr(cache_control, "no-cache") || strcasestr(cache_control, "max-age=0") ||
        strcasestr(cache_control, "must-revalidate") || strcasestr(cache_control, "proxy-revalidate")) 
        return 1;
    return 0;
}

// Initialize the cache
void init_cache_stage3() {
    for (int i = 0; i < CACHE_SIZE; i++) {
        cache[i].data = malloc(CACHE_ENTRY_SIZE);
        if (cache[i].data == NULL) {
            perror("Failed to allocate cache entry");
            exit(1);
        }
        cache[i].valid = 0;
        cache[i].last_used = 0;
        cache[i].data_size = 0;
        memset(cache[i].url, 0, MAX_URL_LENGTH);
    }
}

// Clear the cache
void free_cache_stage3() {
    for (int i = 0; i < CACHE_SIZE; i++) {
        free(cache[i].data);
        cache[i].data = NULL;
    }
}

// Look up the URL in the cache
int find_in_cache_stage3(const char *url) {
    for (int i = 0; i < CACHE_SIZE; i++)
        if (cache[i].valid && strcmp(cache[i].url, url) == 0) return i;
    
    return -1;
}

// Find the cache entry that has been least recently used
int find_lru_entry_stage3() {
    time_t oldest_time = time(NULL);
    int oldest_index = 0;
    
    for (int i = 0; i < CACHE_SIZE; i++) {
        if (!cache[i].valid) return i;
        if (cache[i].last_used < oldest_time) {
            oldest_time = cache[i].last_used;
            oldest_index = i;
        }
    }
    
    return oldest_index;
}

// Add content to the cache
void add_to_cache_stage3(const char *url, const char *data, size_t data_size) {
    
    if (strlen(url) >= MAX_URL_LENGTH || data_size > CACHE_ENTRY_SIZE || data_size == 0) return;
    
    int index = find_lru_entry_stage3();
    
    // Clear old data
    memset(cache[index].url, 0, MAX_URL_LENGTH);
    memset(cache[index].data, 0, CACHE_ENTRY_SIZE);
    
    // Copy new data
    strncpy(cache[index].url, url, MAX_URL_LENGTH - 1);
    memcpy(cache[index].data, data, data_size);
    cache[index].data_size = data_size;
    cache[index].last_used = time(NULL);
    cache[index].valid = 1;
}

// Send the response from the cache
void send_cached_response(int client_fd, int cache_index) {
    if (cache[cache_index].data_size == 0) return;

    // Update last used time
    cache[cache_index].last_used = time(NULL);

    // Send response header
    const char *headers = cache[cache_index].data;
    if (send(client_fd, headers, cache[cache_index].data_size, 0) < 0) return;
}

// Process the response received from the server
void handle_server_response(int client_fd, int target_fd, char *full_url, char *buffer) {
    char *response = malloc(CACHE_ENTRY_SIZE);
    size_t response_size = 0;
    char headers[MAX_HEADER_SIZE] = {0};
    int headers_complete = 0;
    
    if (!response) return;

    // Read and process the response
    while (1) {
        int n = recv(target_fd, buffer, BUFFER_SIZE, 0);
        if (n <= 0) break;

        // Forward to the client
        if (send(client_fd, buffer, n, 0) < 0) break;

        // If you are still collecting headers
        if (!headers_complete && 
            response_size + n < MAX_HEADER_SIZE) {
            memcpy(headers + response_size, buffer, n);
            
            // Find the end tag of the header
            char *end_headers = strstr(headers, "\r\n\r\n");
            if (end_headers) {
                headers_complete = 1;
                *(end_headers + 4) = '\0';
            }
        }

        // Store in the response buffer
        if (response_size + n <= CACHE_ENTRY_SIZE) {
            memcpy(response + response_size, buffer, n);
            response_size += n;
        }
    }

    // Check if it should be cached
    if (strlen(full_url) < MAX_URL_LENGTH && 
        response_size > 0 && 
        headers_complete &&
        !should_not_cache(headers)) {
        add_to_cache_stage3(full_url, response, response_size);
    } else {
        printf("Not caching %s\n", full_url);
        fflush(stdout);
    }

    free(response);
}

void handle_valid_caching(int port) {
    init_cache_stage3();
    
    int listen_fd;
    init_server_socket(port, &listen_fd);
    printf("Valid caching proxy listening on port %d\n", port);

    char buffer[BUFFER_SIZE];
    while (1) {
        int client_fd = accept(listen_fd, NULL, NULL);
        if (client_fd < 0) {
            perror("accept");
            continue;
        }
        
        // Read HTTP request
        memset(buffer, 0, BUFFER_SIZE);
        int total_read = 0;
        
        while (total_read < BUFFER_SIZE - 1) {
            int n = recv(client_fd, buffer + total_read, 
                        BUFFER_SIZE - total_read - 1, 0);
            if (n <= 0) break;
            
            total_read += n;
            buffer[total_read] = '\0';
            
            if (strstr(buffer, "\r\n\r\n")) break;
        }

        if (total_read == 0) {
            close(client_fd);
            continue;
        }

        // Parse the request
        char method[16] = {0};
        char uri[1024] = {0};
        char version[16] = {0};
        char host[256] = {0};
        
        char *saveptr;
        char *line = strtok_r(buffer, "\r\n", &saveptr);
        if (!line || sscanf(line, "%15s %1023s %15s", 
                           method, uri, version) != 3) {
            close(client_fd);
            continue;
        }

        if (!is_cacheable_method(method)) {
            close(client_fd);
            continue;
        }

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

        // Parse the URL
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

        char full_url[URL_BUFFER_SIZE];
        snprintf(full_url, URL_BUFFER_SIZE, "http://%s%s", host, path);

        // Check cache
        int cache_index = find_in_cache_stage3(full_url);
        if (cache_index >= 0) {
            printf("serving %s from cache\n", full_url);
            fflush(stdout);
            send_cached_response(client_fd, cache_index);
            close(client_fd);
            continue;
        }

        // Get from the origin server
        printf("GETting %s\n", full_url);
        fflush(stdout);

        struct hostent *target = gethostbyname(host);
        if (!target) {
            close(client_fd);
            continue;
        }

        int target_fd = socket(AF_INET, SOCK_STREAM, 0);
        if (target_fd < 0) {
            close(client_fd);
            continue;
        }

        struct sockaddr_in target_addr = {0};
        target_addr.sin_family = AF_INET;
        target_addr.sin_port = htons(80);
        memcpy(&target_addr.sin_addr, target->h_addr, target->h_length);

        if (connect(target_fd, (struct sockaddr*)&target_addr, 
                   sizeof(target_addr)) < 0) {
            close(target_fd);
            close(client_fd);
            continue;
        }

        // Send request to origin server
        char request[BUFFER_SIZE];
        snprintf(request, BUFFER_SIZE,
                "GET %s HTTP/1.1\r\n"
                "Host: %s\r\n"
                "Connection: close\r\n"
                "User-Agent: Mozilla/5.0\r\n"
                "Accept: */*\r\n\r\n",
                path, host);

        if (send(target_fd, request, strlen(request), 0) < 0) {
            close(target_fd);
            close(client_fd);
            continue;
        }

        handle_server_response(client_fd, target_fd, full_url, buffer);

        close(target_fd);
        close(client_fd);
    }

    free_cache_stage3();
    close(listen_fd);
}