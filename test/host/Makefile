# Pruebas en el PC (sin ESP32) del algoritmo de marcha, los tests remotos, los avisos y las alarmas.
#   cd test/host && make
# test_rpc necesita cJSON: se usa el que trae ESP-IDF (IDF_PATH). Sin IDF_PATH se omite.
CC ?= gcc
COMP = ../../components
CFLAGS = -std=c11 -Wall -Wextra -Werror -O2 -I$(COMP)/gait/include

BINS = test_gait test_marcha_tests
ifneq ($(IDF_PATH),)
BINS += test_rpc_disabled test_rpc_simulated
endif

all: $(BINS)
	@for t in $(BINS); do ./$$t || exit 1; done
ifeq ($(IDF_PATH),)
	@echo "Omitido test_rpc: define IDF_PATH para usar su cJSON"
endif

test_gait: test_gait.c $(COMP)/gait/gait.c
	$(CC) $(CFLAGS) $^ -lm -o $@

test_marcha_tests: test_marcha_tests.c $(COMP)/marcha_tests/marcha_test_core.c
	$(CC) $(CFLAGS) -I$(COMP)/marcha_tests/include $^ -lm -o $@

CJSON = $(IDF_PATH)/components/json/cJSON
RPC_SRC = test_rpc.c $(COMP)/marcha_tests/marcha_test_core.c $(COMP)/marcha_tests/marcha_tests.c \
          $(COMP)/marcha_reminders/marcha_reminders.c $(COMP)/avisos/avisos.c $(CJSON)/cJSON.c
RPC_INC = -D_POSIX_C_SOURCE=200809L -Istubs -I$(CJSON) \
          $(foreach c,marcha_tests marcha_reminders avisos thingsboard config_store,-I$(COMP)/$(c)/include)

test_rpc_disabled: $(RPC_SRC)
	$(CC) $(CFLAGS) $(RPC_INC) $^ -lm -o $@

test_rpc_simulated: $(RPC_SRC)
	$(CC) $(CFLAGS) $(RPC_INC) -DHOST_SIMULATED_HARDWARE $^ -lm -o $@

clean:
	rm -f test_gait test_marcha_tests test_rpc_disabled test_rpc_simulated

.PHONY: all clean
