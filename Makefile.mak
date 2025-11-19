# Makefile for ICT374 Assignment 2 - Part 2
# Remote Shell Client-Server with Part 1 Shell Integration

CC = gcc
CFLAGS = -Wall -Wextra -std=c99 -D_POSIX_C_SOURCE=200809L -D_GNU_SOURCE -D_DEFAULT_SOURCE
LDFLAGS = -lreadline -lutil

# Assigned port
PORT = 40516

# Targets
SERVER = myserver
CLIENT = myclient
SHELL = myshell

# All programs
ALL_TARGETS = $(SERVER) $(CLIENT) $(SHELL)

# Default target - build everything
all: $(ALL_TARGETS)
	@echo "=========================================="
	@echo "Build complete!"
	@echo "=========================================="
	@echo "Programs built:"
	@echo "  $(SERVER)  - Remote shell server"
	@echo "  $(CLIENT)  - Remote shell client"
	@echo "  $(SHELL)   - Custom shell (from Part 1)"
	@echo ""
	@echo "Usage:"
	@echo "  Start server: ./$(SERVER) [-p port] [-f]"
	@echo "  Start client: ./$(CLIENT) [-h host] [-p port] [-u username]"
	@echo ""
	@echo "Assigned port: $(PORT)"
	@echo "Test credentials: username=test, password=test"
	@echo "=========================================="

# Server
$(SERVER): myserver.c
	$(CC) $(CFLAGS) -o $(SERVER) myserver.c $(LDFLAGS)
	@echo "Built $(SERVER)"

# Client
$(CLIENT): myclient.c
	$(CC) $(CFLAGS) -o $(CLIENT) myclient.c $(LDFLAGS)
	@echo "Built $(CLIENT)"

# Shell (Part 1) - NOTE: You need to provide myshell.c
$(SHELL): myshell.c
	$(CC) $(CFLAGS) -o $(SHELL) myshell.c $(LDFLAGS)
	@echo "Built $(SHELL)"

# Individual builds
server: $(SERVER)

client: $(CLIENT)

shell: $(SHELL)

# Clean
clean:
	rm -f $(ALL_TARGETS)
	rm -f *.o
	rm -f core
	@echo "Cleaned build artifacts"

# Test - starts server in foreground mode
test-server: $(SERVER) $(SHELL)
	@echo "Starting server in foreground mode (Ctrl-C to stop)..."
	@echo "Server will listen on port $(PORT)"
	./$(SERVER) -f

# Test client connection
test-client: $(CLIENT)
	@echo "Testing client connection to localhost:$(PORT)"
	@echo "Use credentials: test/test"
	./$(CLIENT) -h localhost -p $(PORT)

# Help
help:
	@echo "ICT374 Assignment 2 Part 2 - Makefile Help"
	@echo "==========================================="
	@echo ""
	@echo "Targets:"
	@echo "  make          - Build all programs (server, client, shell)"
	@echo "  make all      - Same as 'make'"
	@echo "  make server   - Build only the server"
	@echo "  make client   - Build only the client"
	@echo "  make shell    - Build only the shell"
	@echo "  make clean    - Remove all built files"
	@echo "  make test-server - Run server in foreground for testing"
	@echo "  make test-client - Run client to connect to localhost"
	@echo "  make help     - Show this help message"
	@echo ""
	@echo "Server usage:"
	@echo "  ./myserver [-p port] [-f]"
	@echo "    -p port : Listen on specified port (default: $(PORT))"
	@echo "    -f      : Run in foreground (don't daemonize)"
	@echo ""
	@echo "Client usage:"
	@echo "  ./myclient [-h host] [-p port] [-u username]"
	@echo "    -h host     : Server hostname (default: localhost)"
	@echo "    -p port     : Server port (default: $(PORT))"
	@echo "    -u username : Username for authentication"
	@echo ""
	@echo "Test accounts:"
	@echo "  test/test"
	@echo "  admin/admin123"
	@echo "  student/pass123"

.PHONY: all server client shell clean test-server test-client help