#pragma once
#ifndef PROTOCOL_H
#define PROTOCOL_H

/* Maximum sizes */
#define PROTO_MAX_MSG   (1 << 22)   /* 4 MB per message          */
#define PROTO_MAX_LINE  4096        /* max single-line SQL length */

/*
 * Wire format (length-prefixed messages):
 *   [uint32_t length][payload bytes]
 *
 * Client → Server : the raw SQL string
 * Server → Client : response in text form
 *
 * Response tags embedded in the text stream:
 *   ROW\t<col_count>\t<name1>\t<name2>\t…\t<val1>\t<val2>\t…\n
 *   OK\n
 *   ERR\t<message>\n
 */

#define PROTO_TAG_ROW "ROW"
#define PROTO_TAG_OK  "OK"
#define PROTO_TAG_ERR "ERR"

#endif /* PROTOCOL_H */
