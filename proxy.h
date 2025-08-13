#ifndef PROXY_H
#define PROXY_H

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <netdb.h>
#include <unistd.h>
#include <arpa/inet.h>
#include <netinet/in.h>
#include <time.h>
#include <ctype.h>

#define DEFAULT_PORT 8000
#define BUFFER_SIZE 4096

#define CACHE_SIZE 10              // store website num
#define CACHE_ENTRY_SIZE 102400    // 100kB size
#define URL_BUFFER_SIZE 2048       // use it to store the full url
#define MAX_URL_LENGTH 1000        // set the maximum url length

#define MAX_HEADER_SIZE 8192

typedef struct {
  char url[MAX_URL_LENGTH];
  char *data;
  size_t data_size;
  time_t last_used;
  time_t expires_at;
  char last_modified[128];      // Last-Modified header value
  char etag[128];              // ETag header value
  int valid;
} CacheEntry;


// stage 1
void handle_simple_proxy(int port);
void init_server_socket(int port, int *listen_fd);

// stage 2
void handle_naive_caching(int port);

// stage 3
void handle_valid_caching(int port);

// stage 4
void handle_expiration(int port);

// stage 5
void handle_check_update(int port);


#endif