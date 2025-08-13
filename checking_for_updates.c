#include "proxy.h"

static CacheEntry cache[CACHE_SIZE];

// Initialize cache
static void init_cache_stage5() {
    for (int i = 0; i < CACHE_SIZE; i++) {
        cache[i].data = malloc(CACHE_ENTRY_SIZE);
        if (!cache[i].data) {
            perror("malloc cache entry");
            exit(EXIT_FAILURE);
        }
        memset(cache[i].data, 0, CACHE_ENTRY_SIZE);
        memset(cache[i].url, 0, MAX_URL_LENGTH);
        memset(cache[i].last_modified, 0, 128);
        memset(cache[i].etag, 0, 128);
        cache[i].data_size = 0;
        cache[i].last_used = 0;
        cache[i].expires_at = 0;
        cache[i].valid = 0;
    }
}

// Clean up cache
static void cleanup_cache_stage5() {
    for (int i = 0; i < CACHE_SIZE; i++) {
        if (cache[i].data) {
            free(cache[i].data);
            cache[i].data = NULL;
        }
    }
}

// Find URL in cache
static int find_in_cache_stage5(const char* url) {
    for (int i = 0; i < CACHE_SIZE; i++) {
        if (cache[i].valid && strcmp(cache[i].url, url) == 0) {
            return i;
        }
    }
    return -1;
}

// Find least recently used entry
static int find_lru_stage5() {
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

// Extract max-age from headers
static int get_max_age_stage5(const char* headers) {
    const char* cache_control = strcasestr(headers, "\r\nCache-Control:");
    if (!cache_control) return -1;
    
    const char* max_age = strstr(cache_control, "max-age=");
    if (!max_age) return -1;
    
    return atoi(max_age + 8);
}

// Extract validation headers
static void get_validation_headers_stage5(const char* headers, 
                                        char* last_modified, size_t lm_size,
                                        char* etag, size_t etag_size) {
    // Extract Last-Modified
    const char* lm = strcasestr(headers, "\r\nLast-Modified: ");
    if (lm) {
        lm += 16;
        const char* end = strstr(lm, "\r\n");
        if (end && (size_t)(end - lm) < lm_size) {
            strncpy(last_modified, lm, end - lm);
            last_modified[end - lm] = '\0';
        }
    }
    
    // Extract ETag
    const char* et = strcasestr(headers, "\r\nETag: ");
    if (et) {
        et += 8;
        const char* end = strstr(et, "\r\n");
        if (end && (size_t)(end - et) < etag_size) {
            strncpy(etag, et, end - et);
            etag[end - et] = '\0';
        }
    }
}

// Check if entry is stale
static int is_stale_stage5(int cache_index) {
    if (!cache[cache_index].valid) return 1;
    if (cache[cache_index].expires_at == 0) return 0;
    
    time_t current_time = time(NULL);
    return cache[cache_index].expires_at > 0 && current_time > cache[cache_index].expires_at;
}

// Check if response is 304 Not Modified
static int is_not_modified_stage5(const char* response) {
    char status_line[128] = {0};
    sscanf(response, "%127[^\r\n]", status_line);
    return strstr(status_line, "304 Not Modified") != NULL;
}

// Read complete request
static int read_request_stage5(int fd, char* buffer, size_t size) {
    int total = 0;
    while (total < (int)size - 1) {
        int n = recv(fd, buffer + total, size - total - 1, 0);
        if (n <= 0) return -1;
        
        total += n;
        buffer[total] = '\0';
        
        if (strstr(buffer, "\r\n\r\n")) break;
    }
    return total;
}

// Parse request
static int parse_request_stage5(const char* request, char* method, char* uri, 
                              char* version, char* host) {
    char *saveptr;
    char *line = strtok_r((char*)request, "\r\n", &saveptr);
    if (!line || sscanf(line, "%15s %1023s %15s", method, uri, version) != 3) {
        return -1;
    }
    
    while ((line = strtok_r(NULL, "\r\n", &saveptr))) {
        if (strncasecmp(line, "Host: ", 6) == 0) {
            strcpy(host, line + 6);
            return 0;
        }
    }
    return -1;
}

// Update cache entry
static void update_cache_stage5(const char* url, const char* data, 
                              size_t size, int max_age) {
    if (strlen(url) >= MAX_URL_LENGTH || size > CACHE_ENTRY_SIZE) return;
    
    int index = find_in_cache_stage5(url);
    if (index < 0) {
        index = find_lru_stage5();
    }
    
    strncpy(cache[index].url, url, MAX_URL_LENGTH - 1);
    memcpy(cache[index].data, data, size);
    cache[index].data_size = size;
    cache[index].last_used = time(NULL);
    cache[index].valid = 1;
    
    if (max_age > 0) {
        cache[index].expires_at = time(NULL) + max_age;
        // printf("Debug: Setting expiration to %ld seconds from now\n", (long)max_age);
    } else {
        cache[index].expires_at = 0;
    }
    
    get_validation_headers_stage5(data, 
                                cache[index].last_modified, sizeof(cache[index].last_modified),
                                cache[index].etag, sizeof(cache[index].etag));
}

// Connect to server
static int connect_to_server_stage5(const char* host) {
    struct hostent* server = gethostbyname(host);
    if (!server) return -1;
    
    int fd = socket(AF_INET, SOCK_STREAM, 0);
    if (fd < 0) return -1;
    
    struct sockaddr_in addr = {0};
    addr.sin_family = AF_INET;
    addr.sin_port = htons(80);
    memcpy(&addr.sin_addr, server->h_addr, server->h_length);
    
    if (connect(fd, (struct sockaddr*)&addr, sizeof(addr)) < 0) {
        close(fd);
        return -1;
    }
    
    return fd;
}

// Forward response to client and optionally cache it
static void handle_server_response_stage5(int client_fd, int server_fd, 
                                        const char* url) {
    char buffer[BUFFER_SIZE];
    char* response = malloc(CACHE_ENTRY_SIZE);
    size_t response_size = 0;
    int headers_complete = 0;
    int is_304 = 0;
    
    if (!response) return;
    
    while (1) {
        int n = recv(server_fd, buffer, BUFFER_SIZE, 0);
        if (n <= 0) break;
        
        send(client_fd, buffer, n, 0);
        
        if (response_size + n <= CACHE_ENTRY_SIZE) {
            memcpy(response + response_size, buffer, n);
            response_size += n;
            
            if (!headers_complete && strstr(response, "\r\n\r\n")) {
                headers_complete = 1;
                is_304 = is_not_modified_stage5(response);
            }
        }
    }
    
    if (headers_complete) {
        int cache_index = find_in_cache_stage5(url);
        if (is_304 && cache_index >= 0) {
            printf("Entry refreshed\n");
            fflush(stdout);
            
            int max_age = get_max_age_stage5(response);
            if (max_age > 0) {
                cache[cache_index].expires_at = time(NULL) + max_age;
            }
        } else if (response_size > 0) {
            int max_age = get_max_age_stage5(response);
            if (max_age > 0) {
                update_cache_stage5(url, response, response_size, max_age);
            }
        }
    }
    
    free(response);
}

// Handle stale cache entry
static void handle_stale_cache_stage5(int client_fd, int cache_index,
                                    const char* host, const char* path,
                                    const char* url) {
    int server_fd = connect_to_server_stage5(host);
    if (server_fd < 0) return;
    
    // Construct validation request
    char request[BUFFER_SIZE];
    int len = snprintf(request, BUFFER_SIZE,
                      "GET %s HTTP/1.1\r\n"
                      "Host: %s\r\n"
                      "Connection: close\r\n",
                      path, host);
    
    // Add validation headers
    if (cache[cache_index].last_modified[0]) {
        len += snprintf(request + len, BUFFER_SIZE - len,
                       "If-Modified-Since: %s\r\n",
                       cache[cache_index].last_modified);
    }
    if (cache[cache_index].etag[0]) {
        len += snprintf(request + len, BUFFER_SIZE - len,
                       "If-None-Match: %s\r\n",
                       cache[cache_index].etag);
    }
    len += snprintf(request + len, BUFFER_SIZE - len, "\r\n");
    
    if (send(server_fd, request, len, 0) < 0) {
        close(server_fd);
        return;
    }
    
    handle_server_response_stage5(client_fd, server_fd, url);
    close(server_fd);
}

void handle_check_update(int port) {
    init_cache_stage5();
    
    int listen_fd;
    init_server_socket(port, &listen_fd);
    printf("Proxy server with update checking listening on port %d\n", port);
    
    while (1) {
        int client_fd = accept(listen_fd, NULL, NULL);
        if (client_fd < 0) continue;
        
        char buffer[BUFFER_SIZE] = {0};
        if (read_request_stage5(client_fd, buffer, BUFFER_SIZE) < 0) {
            close(client_fd);
            continue;
        }
        
        char method[16] = {0}, uri[1024] = {0}, version[16] = {0}, host[256] = {0};
        if (parse_request_stage5(buffer, method, uri, version, host) < 0) {
            close(client_fd);
            continue;
        }
        
        char path[1024] = "/";
        if (strstr(uri, "http://") == uri) {
            char* path_start = strchr(uri + 7, '/');
            if (path_start) strncpy(path, path_start, sizeof(path) - 1);
        } else {
            strncpy(path, uri, sizeof(path) - 1);
        }
        
        char full_url[URL_BUFFER_SIZE];
        snprintf(full_url, URL_BUFFER_SIZE, "http://%s%s", host, path);
        
        int cache_index = find_in_cache_stage5(full_url);
        if (cache_index >= 0) {
            if (is_stale_stage5(cache_index)) {
                printf("Stale entry for %s\n", full_url);
                printf("GETting %s\n", full_url);
                fflush(stdout);
                
                handle_stale_cache_stage5(client_fd, cache_index, host, path, full_url);
            } else {
                printf("serving %s from cache\n", full_url);
                fflush(stdout);
                
                send(client_fd, cache[cache_index].data, 
                     cache[cache_index].data_size, 0);
                cache[cache_index].last_used = time(NULL);
            }
        } else {
            printf("GETting %s\n", full_url);
            fflush(stdout);
            
            int server_fd = connect_to_server_stage5(host);
            if (server_fd < 0) {
                close(client_fd);
                continue;
            }
            
            char request[BUFFER_SIZE];
            snprintf(request, BUFFER_SIZE,
                    "GET %s HTTP/1.1\r\n"
                    "Host: %s\r\n"
                    "Connection: close\r\n\r\n",
                    path, host);
            
            if (send(server_fd, request, strlen(request), 0) < 0) {
                close(server_fd);
                close(client_fd);
                continue;
            }
            
            handle_server_response_stage5(client_fd, server_fd, full_url);
            close(server_fd);
        }
        
        close(client_fd);
    }
    
    cleanup_cache_stage5();
    close(listen_fd);
}