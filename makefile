CC      = gcc
CFLAGS  = -Wall -Wextra -g -std=c11
LDFLAGS = -lreadline
OBJS    = main.o parser.o exec.o builtin.o history.o utils.o
TARGET  = myshell

$(TARGET): $(OBJS)
	$(CC) $(CFLAGS) -o $@ $(OBJS) $(LDFLAGS)

%.o: %.c myshell.h
	$(CC) $(CFLAGS) -c $< -o $@

clean:
	rm -f $(OBJS) $(TARGET)

run: $(TARGET)
	./$(TARGET)

.PHONY: clean run
