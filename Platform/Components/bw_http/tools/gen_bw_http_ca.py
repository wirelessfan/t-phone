#!/usr/bin/env python3
import argparse
import base64
import os
import re


def read_cert_der(path):
    if (path is None) or (not os.path.exists(path)):
        return None

    with open(path, "r", encoding="utf-8") as f:
        pem = f.read()

    m = re.search(
        r"-----BEGIN CERTIFICATE-----\s*(.*?)\s*-----END CERTIFICATE-----",
        pem,
        re.S,
    )
    if m is None:
        raise SystemExit("missing PEM certificate block: %s" % path)

    b64 = re.sub(r"\s+", "", m.group(1))
    return base64.b64decode(b64, validate=True)


def render_array(name, der):
    if der is None:
        return ""

    values = ["0x%02x" % b for b in der]
    lines = []
    for i in range(0, len(values), 12):
        line_values = values[i:i + 12]
        suffix = "," if i + 12 < len(values) else ""
        lines.append("    " + ", ".join(line_values) + suffix)
    body = "\n".join(lines)

    return """static const unsigned char %s[] = {
%s
};
""" % (name, body)


def render_c(private_der, private_path, public_der, public_path):
    arrays = [render_array("s_bw_http_private_ca_der", private_der)]
    if public_der is not None:
        arrays.append(render_array("s_bw_http_public_ca_der", public_der))
    arrays_text = "\n".join(arrays)

    public_der_expr = "s_bw_http_public_ca_der" if public_der is not None else "NULL"
    public_len_expr = "sizeof(s_bw_http_public_ca_der)" if public_der is not None else "0u"

    return """/* Auto-generated from private=%s public=%s. Do not edit. */
#include "bw_http_client.h"

#include <stddef.h>

%s

const unsigned char *bw_http_private_ca_der(void)
{
    return s_bw_http_private_ca_der;
}

size_t bw_http_private_ca_der_len(void)
{
    return sizeof(s_bw_http_private_ca_der);
}

const unsigned char *bw_http_public_ca_der(void)
{
    return %s;
}

size_t bw_http_public_ca_der_len(void)
{
    return %s;
}

const unsigned char *bw_http_default_ca_der(void)
{
    return bw_http_private_ca_der();
}

size_t bw_http_default_ca_der_len(void)
{
    return bw_http_private_ca_der_len();
}
""" % (
        private_path.replace("\\", "/"),
        public_path.replace("\\", "/"),
        arrays_text,
        public_der_expr,
        public_len_expr,
    )


def write_if_changed(path, content):
    old = None
    if os.path.exists(path):
        with open(path, "r", encoding="utf-8") as f:
            old = f.read()
    if old == content:
        return
    os.makedirs(os.path.dirname(path), exist_ok=True)
    with open(path, "w", encoding="utf-8", newline="\n") as f:
        f.write(content)


def main():
    parser = argparse.ArgumentParser(description="Generate bw_http CA DER C source")
    parser.add_argument("--input", required=True)
    parser.add_argument("--public-input", required=True)
    parser.add_argument("--output", required=True)
    args = parser.parse_args()

    private_der = read_cert_der(args.input)
    public_der = read_cert_der(args.public_input)
    write_if_changed(args.output, render_c(private_der, args.input, public_der, args.public_input))


if __name__ == "__main__":
    main()
