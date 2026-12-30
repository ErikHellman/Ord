#!/bin/sh
# SPDX-FileCopyrightText: 2026 The Ord authors
# SPDX-License-Identifier: Apache-2.0
#
# A build without a key has no way to send: not the class for it, and not the program ord-send. Ord
# itself never has the code of the request.
ord=$1
send=$2
sends=$3
if grep -a -q VakaSender "$ord"; then found=yes; else found=no; fi
[ "$found" = "$sends" ] || { echo "The class for sending: $found, but it should be: $sends"; exit 1; }
if [ -e "$send" ]; then found=yes; else found=no; fi
[ "$found" = "$sends" ] || { echo "The program ord-send: $found, but it should be: $sends"; exit 1; }
for word in ingest/v1 X-Vaka-Key; do
    if grep -a -q -e "$word" "$ord"; then echo "Ord has $word"; exit 1; fi
done
