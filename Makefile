CC = gcc
CFLAGG = -Wall -Wextra -Werror -g

SRCS = proxy.c simple_proxy.c naive_caching.c valid_caching.c expiration.c checking_for_updates.c
OBJS = $(SRCS:.c=.o)
EXEC = proxy

all: $(EXEC)

$(EXEC): $(OBJS)
	$(CC) $(CFLAGG) $(OBJS) -o $(EXEC)

%.o: %.c
	$(CC) $(CFLAGG) -c $< -o $@

clean:
	rm -f $(OBJS) $(EXEC)