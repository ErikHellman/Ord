#!/bin/sh
# SPDX-FileCopyrightText: 2026 The Ord authors
# SPDX-License-Identifier: Apache-2.0
#
# A build without a key has no way to send: not the path, the header or the class for it.
ord=$1
sends=$2
for word in ingest/v1 X-Vaka-Key VakaSender; do
    if grep -a -q -e "$word" "$ord"; then found=yes; else found=no; fi
    if [ "$found" != "$sends" ]; then
        echo "$word in the program: $found, but it should be: $sends"
        exit 1
    fi
done
