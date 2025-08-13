#include "proxy.h"

static CacheEntry cache[CACHE_SIZE];

// Extract the max-age value from the response header
static int get_max_age(const char* headers) {
    const char* cache_control = strcasestr(headers, "\r\nCache-Control:");
    if (!cache_control) return -1;
    
    const char* max_age = strstr(cache_control, "max-age=");
    if (!max_age) return -1;
    
    // Find the numeric part
    max_age += 8;  // jump "max-age="
    return atoi(max_age);
}

// Check if the cache entry is expired
static int is_stale(int cache_index) {
    time_t current_time = time(NULL);
    return cache[cache_index].expires_at > 0 && current_time > cache[cache_index].expires_at;
}

static void init_cache() {
    for (int i = 0; i < CACHE_SIZE; i++) {
        cache[i].data = malloc(CACHE_ENTRY_SIZE);
        if (cache[i].data == NULL) {
            perror("malloc cache entry");
            exit(EXIT_FAILURE);
        }
        cache[i].valid = 0;
        cache[i].data_size = 0;
        cache[i].last_used = 0;
        cache[i].expires_at = 0;
        memset(cache[i].url, 0, MAX_URL_LENGTH);
    }
}

// Find the index of the URL in the cache
static int find_in_cache(const char* url) {
    for (int i = 0; i < CACHE_SIZE; i++) {
        if (cache[i].valid && strcmp(cache[i].url, url) == 0) {
            return i;
        }
    }
    return -1;
}

// Find the least recently used cache entry
static int find_lru() {
    time_t oldest = time(NULL);
    int index = 0;
    
    for (int i = 0; i < CACHE_SIZE; i++) {
        if (!cache[i].valid) return i;
        if (cache[i].last_used < oldest) {
            oldest = cache[i].last_used;
            index = i;
        }
    }
    return index;
}

// Update or add cache entry
static void update_cache(const char* url, const char* data, size_t size, int max_age) {
    if (strlen(url) >= MAX_URL_LENGTH || size > CACHE_ENTRY_SIZE) return;
    
    // First find an existing entry
    int index = find_in_cache(url);
    if (index < 0) {
        // If it doesn't exist, find a new location
        index = find_lru();
    }
    
    // Update cache content
    strncpy(cache[index].url, url, MAX_URL_LENGTH - 1);
    memcpy(cache[index].data, data, size);
    cache[index].data_size = size;
    cache[index].last_used = time(NULL);
    cache[index].valid = 1;
    
    // Set a new expiration time
    if (max_age > 0) {
        cache[index].expires_at = time(NULL) + max_age;
    } else {
        cache[index].expires_at = 0;  // No expiration time
    }
}

// Process the response from the server
static void handle_server_response(int client_fd, int server_fd, const char* url) {
    char* response = malloc(CACHE_ENTRY_SIZE);
    char* headers = malloc(MAX_HEADER_SIZE);
    char buffer[BUFFER_SIZE];
    size_t response_size = 0;
    size_t headers_size = 0;
    int headers_complete = 0;
    
    if (!response || !headers) {
        free(response);
        free(headers);
        return;
    }
    
    // Receive server response
    while (1) {
        int n = recv(server_fd, buffer, BUFFER_SIZE, 0);
        if (n <= 0) break;
        
        // Forward to the client
        send(client_fd, buffer, n, 0);
        
        // Collect response headers
        if (!headers_complete && headers_size + n < MAX_HEADER_SIZE) {
            memcpy(headers + headers_size, buffer, n);
            headers_size += n;
            
            char* end = strstr(headers, "\r\n\r\n");
            if (end) {
                headers_complete = 1;
                *(end + 4) = '\0';
            }
        }
        
        // Collect the complete response
        if (response_size + n <= CACHE_ENTRY_SIZE) {
            memcpy(response + response_size, buffer, n);
            response_size += n;
        }
    }
    
    // Process cache
    if (headers_complete && response_size > 0) {
        int max_age = get_max_age(headers);
        if (max_age > 0) {
            update_cache(url, response, response_size, max_age);
        } else {
            printf("Not caching %s\n", url);
            fflush(stdout);
        }
    }
    
    free(response);
    free(headers);
}

void handle_expiration(int port) {
    init_cache();
    
    int listen_fd;
    init_server_socket(port, &listen_fd);
    printf("Proxy server listening on port %d\n", port);
    
    while (1) {
        int client_fd = accept(listen_fd, NULL, NULL);
        if (client_fd < 0) {
            perror("accept");
            continue;
        }
        
        // Read request
        char buffer[BUFFER_SIZE] = {0};
        int total = 0;
        
        while (total < BUFFER_SIZE - 1) {
            int n = recv(client_fd, buffer + total, BUFFER_SIZE - total - 1, 0);
            if (n <= 0) break;
            total += n;
            if (strstr(buffer, "\r\n\r\n")) break;
        }
        
        // Parse the request
        char method[16], uri[1024], version[16], host[256];
        char* line = strtok(buffer, "\r\n");
        if (!line || sscanf(line, "%15s %1023s %15s", method, uri, version) != 3) {
            close(client_fd);
            continue;
        }
        
        // Get the Host header
        while ((line = strtok(NULL, "\r\n"))) {
            if (strncasecmp(line, "Host: ", 6) == 0) {
                strncpy(host, line + 6, sizeof(host) - 1);
                break;
            }
        }
        
        // Construct a complete URL
        char path[1024] = "/";
        if (strstr(uri, "http://") == uri) {
            char* path_start = strchr(uri + 7, '/');
            if (path_start) strncpy(path, path_start, sizeof(path) - 1);
        } else {
            strncpy(path, uri, sizeof(path) - 1);
        }
        
        char full_url[URL_BUFFER_SIZE];
        snprintf(full_url, URL_BUFFER_SIZE, "http://%s%s", host, path);
        
        // Check cache
        int cache_index = find_in_cache(full_url);
        if (cache_index >= 0) {
            if (is_stale(cache_index)) {
                // The cache has expired
                printf("Stale entry for %s\n", full_url);
                printf("GETting %s\n", full_url);
                fflush(stdout);
            } else {
                // Cache is valid
                printf("serving %s from cache\n", full_url);
                fflush(stdout);
                send(client_fd, cache[cache_index].data, cache[cache_index].data_size, 0);
                cache[cache_index].last_used = time(NULL);
                close(client_fd);
                continue;
            }
        } else {
            printf("GETting %s\n", full_url);
            fflush(stdout);
        }
        
        // Connect to the source server
        struct hostent* server = gethostbyname(host);
        if (!server) {
            close(client_fd);
            continue;
        }
        
        int server_fd = socket(AF_INET, SOCK_STREAM, 0);
        if (server_fd < 0) {
            close(client_fd);
            continue;
        }
        
        struct sockaddr_in server_addr = {0};
        server_addr.sin_family = AF_INET;
        server_addr.sin_port = htons(80);
        memcpy(&server_addr.sin_addr, server->h_addr, server->h_length);
        
        if (connect(server_fd, (struct sockaddr*)&server_addr, sizeof(server_addr)) < 0) {
            close(server_fd);
            close(client_fd);
            continue;
        }
        
        // Send request to the origin server
        char request[BUFFER_SIZE];
        snprintf(request, BUFFER_SIZE,
                "GET %s HTTP/1.1\r\n"
                "Host: %s\r\n"
                "Connection: close\r\n"
                "User-Agent: Mozilla/5.0\r\n"
                "Accept: */*\r\n\r\n",
                path, host);
        send(server_fd, request, strlen(request), 0);
        
        // Process the server response
        handle_server_response(client_fd, server_fd, full_url);
        
        close(server_fd);
        close(client_fd);
    }
    
    // Clean up resources
    for (int i = 0; i < CACHE_SIZE; i++) {
        free(cache[i].data);
    }
    close(listen_fd);
}