CFLAGS := -Wall -Wextra
SERVER_SRC := animate_server.c server_handler.c server_utils.c server_shudown.c

.PHONY: default libanimate clean all

default: animate_server animate_client

libanimate:
	@if [ ! -d $@ ]; then \
		echo "ERROR: libanimate not found" > /dev/stderr; \
		echo "Download and unzip libanimate.zip from P2 resources" > /dev/stderr; \
		false; \
	fi


animate_server: $(SERVER_SRC) | libanimate
	gcc $(CFLAGS) $^ -I libanimate/include -Llibanimate/lib -lanimate -o $@

animate_client: animate_client.c client_utils.c
	gcc $(CFLAGS) $^ -o $@

clean:
	rm -f animate_server animate_client FIFO_*

all: default
