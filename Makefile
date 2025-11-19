CC = gcc
CFLAGS = -Wall -Wextra -std=c99 -D_POSIX_C_SOURCE=200809L -D_GNU_SOURCE -D_DEFAULT_SOURCE
LDFLAGS = -lutil -lreadline

SERVER = myserver
CLIENT = myclient

all: $(SERVER) $(CLIENT)
	@echo "Build complete for Part 2"
	@echo "Server: ./$(SERVER) [-p port] [-f]"
	@echo "Client: ./$(CLIENT) [-h host] [-p port] [-u username]"

$(SERVER): myserver.c
	$(CC) $(CFLAGS) -o $(SERVER) myserver.c $(LDFLAGS)

$(CLIENT): myclient.c
	$(CC) $(CFLAGS) -o $(CLIENT) myclient.c $(LDFLAGS)

clean:
	rm -f $(SERVER) $(CLIENT) *.o

.PHONY: all clean
