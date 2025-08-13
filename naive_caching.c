#include "proxy.h"

static CacheEntry cache[CACHE_SIZE];

// initialize the cache
void init_cache() {
    for (int i = 0; i < CACHE_SIZE; i++) {
        cache[i].data = malloc(CACHE_ENTRY_SIZE);
        cache[i].valid = 0;
        cache[i].last_used = 0;
        cache[i].data_size = 0;
        memset(cache[i].url, 0, MAX_URL_LENGTH);
    }
}

// free the cache
void free_cache() {
    for (int i = 0; i < CACHE_SIZE; i++) {
        free(cache[i].data);
    }
}

// find a url in the cache
int find_in_cache(const char *url) {
    for (int i = 0; i < CACHE_SIZE; i++) {
        if (cache[i].valid && strcmp(cache[i].url, url) == 0) {
            return i;
        }
    }
    return -1;
}

// find the least recently used cache entry
int find_lru_entry() {
    time_t oldest_time = time(NULL);
    int oldest_index = 0;
    
    for (int i = 0; i < CACHE_SIZE; i++) {
        if (!cache[i].valid) {
            return i;
        }
        if (cache[i].last_used < oldest_time) {
            oldest_time = cache[i].last_used;
            oldest_index = i;
        }
    }
    
    return oldest_index;
}

// add an entry to the cache
void add_to_cache(const char *url, const char *data, size_t data_size) {
    
    if (strlen(url) >= MAX_URL_LENGTH || data_size > CACHE_ENTRY_SIZE) return;
    
    int index = find_lru_entry();
    
    strncpy(cache[index].url, url, MAX_URL_LENGTH - 1);
    memcpy(cache[index].data, data, data_size);
    cache[index].data_size = data_size;
    cache[index].last_used = time(NULL);
    cache[index].valid = 1;
}

void handle_naive_caching(int port) {
    init_cache();
    
    int listen_fd;
    init_server_socket(port, &listen_fd);

    printf("Naive caching proxy listening on port %d\n", port);

    while (1) {
        int client_fd = accept(listen_fd, NULL, NULL);
        if (client_fd < 0) {
            perror("accept");
            continue;
        }

        char buffer[BUFFER_SIZE] = {0};
        int total_read = 0;
        
        // read the http request headers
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

        // parse the request
        char method[16] = {0};
        char uri[1024] = {0};
        char version[16] = {0};
        char host[256] = {0};
        
        char *saveptr;
        char *line = strtok_r(buffer, "\r\n", &saveptr);
        if (!line || sscanf(line, "%15s %1023s %15s", method, uri, version) != 3) {
            close(client_fd);
            continue;
        }

        if (strcmp(method, "GET") != 0) {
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

        // construct full URL for cache lookup
        char full_url[URL_BUFFER_SIZE];
        snprintf(full_url, URL_BUFFER_SIZE, "http://%s%s", host, path);

        // check cache
        int cache_index = find_in_cache(full_url);
        if (cache_index >= 0) {
            // cache hit
            printf("serving %s from cache\n", full_url);
            fflush(stdout);

            cache[cache_index].last_used = time(NULL);
            
            int total_sent = 0;
            while (total_sent < (int)cache[cache_index].data_size) {
                int sent = send(client_fd, 
                              cache[cache_index].data + total_sent,
                              cache[cache_index].data_size - total_sent, 
                              0);
                if (sent <= 0) break;
                total_sent += sent;
            }
            
            close(client_fd);
            continue;
        }

        // cache miss
        printf("GETting %s\n", full_url);
        fflush(stdout);

        // connect to target server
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

        if (connect(target_fd, (struct sockaddr*)&target_addr, sizeof(target_addr)) < 0) {
            close(target_fd);
            close(client_fd);
            continue;
        }

        // send request to target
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

        // buffer for storing complete response
        char *response = malloc(CACHE_ENTRY_SIZE);
        size_t response_size = 0;

        // receive and forward response
        while (1) {
            int n = recv(target_fd, buffer, BUFFER_SIZE, 0);
            if (n <= 0) break;

            // forward to client
            int sent = send(client_fd, buffer, n, 0);
            if (sent <= 0) break;

            // add to response buffer if there's space
            if (response_size + n <= CACHE_ENTRY_SIZE) {
                memcpy(response + response_size, buffer, n);
                response_size += n;
            }
        }

        // cache the response if url is not too long
        if (strlen(full_url) < MAX_URL_LENGTH && response_size > 0) {
            add_to_cache(full_url, response, response_size);
        }

        free(response);
        close(target_fd);
        close(client_fd);
    }

    free_cache();
    close(listen_fd);
}