# Pruebas en el PC (sin ESP32) del algoritmo de marcha.
#   cd test/host && make
CC ?= gcc
CFLAGS = -std=c11 -Wall -Wextra -Werror -O2 -I../../components/gait/include

test_gait: test_gait.c ../../components/gait/gait.c
	$(CC) $(CFLAGS) $^ -lm -o $@
	./$@

clean:
	rm -f test_gait

.PHONY: clean
