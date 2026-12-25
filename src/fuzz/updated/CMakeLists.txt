# The update service's (zirah-updated, root) readers of what an update server
# sends (src/updated/pieces.cpp, smaller updates):
#   updated-pieces-fetch  the server's answers to byte-range requests, taken
#                         piece by piece before anything is checked
#   updated-pieces-list   a piece list (.pieces; signed through SHA256SUMS
#                         before it's read, fuzzed as it's cheap)
# SHA256SUMS and its two signatures go to gpg and openssl as they came
# (nothing of ours reads them first); everything else is read only after
# its SHA-256 matched the signed list.
find_package(Qt6 REQUIRED COMPONENTS Network)
set(_upd ${CMAKE_SOURCE_DIR}/updated)
zirah_fuzz(updated-pieces-fetch SOURCES piecesfetch.cpp ${_upd}/pieces.cpp ${_upd}/pieces.h LIBS Qt6::Core Qt6::Network)
zirah_fuzz(updated-pieces-list SOURCES pieceslist.cpp ${_upd}/pieces.cpp ${_upd}/pieces.h LIBS Qt6::Core Qt6::Network)
