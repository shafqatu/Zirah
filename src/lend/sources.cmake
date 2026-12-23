# Lend it safely's part that goes into other programs (the shell, the lock
# screen, the greeter, Control Panel): the Lend singleton (client/lendinfo.h).
# Each of them adds ${ZIRAH_LEND_CLIENT} to its sources and
# ${ZIRAH_LEND_INCLUDES} to its include folders.
set(ZIRAH_LEND_CLIENT ${CMAKE_SOURCE_DIR}/lend/client/lendinfo.cpp ${CMAKE_SOURCE_DIR}/lend/client/lendinfo.h)
set(ZIRAH_LEND_INCLUDES ${CMAKE_SOURCE_DIR}/lend/client)
