# gzip

Compress and decompress [gzip](https://www.rfc-editor.org/rfc/rfc1952) data, written in Spice. The DEFLATE coder and the
CRC-32 are part of the package, so it needs no `zlib`.

- Decompression of every DEFLATE stream (stored, fixed and dynamic Huffman blocks) and of multi-member gzip files, with
  CRC-32 and size verification
- Compression with LZ77 and the fixed Huffman code; the output is readable by `gzip`, `zlib` and every other tool
- A size limit for decompression, as protection against decompression bombs
- Data is passed as `Vector<byte>`; helpers read and write files

## Installation

```toml
[dependencies]
gzip = "^0.1.0"
```

```spice
import "spice_packages/gzip/gzip";
```

## Quick start

```spice
import "std/data/vector";
import "spice_packages/gzip/gzip";

f<int> main() {
    const Vector<byte> text = gzipBytesOf(String("Hello, hello, hello, hello gzip!"));

    // Compress
    const Vector<byte> packed = gzipCompress(text);
    gzipWriteFile("hello.gz", packed);

    // Decompress, with a limit of 1 MiB
    Vector<byte> unpacked;
    String error;
    if !gzipDecompress(packed, unpacked, error, 1048576l) {
        printf("Invalid data: %s\n", error.getRaw());
        return 1;
    }
    printf("%lu bytes\n", unpacked.getSize());
    return 0;
}
```

## API

| Function                                                               | Description                                                       |
|------------------------------------------------------------------------|-------------------------------------------------------------------|
| `gzipCompress(const Vector<byte>& data) -> Vector<byte>`               | Compresses data to a gzip stream                                  |
| `gzipDecompress(data, out, error, maxSize = 0l) -> bool`               | Decompresses and verifies a gzip stream. `maxSize` 0 means no limit |
| `gzipDeflate(const Vector<byte>& data) -> Vector<byte>`                | Compresses to a raw DEFLATE stream (as used in zip files)         |
| `gzipInflate(data, start, out, error, maxSize = 0l) -> long`           | Decompresses a raw DEFLATE stream, returns the end offset or -1   |
| `gzipIsGzip(const Vector<byte>& data) -> bool`                         | Checks for the gzip magic number                                  |
| `gzipCrc32(const Vector<byte>& data) -> unsigned int`                  | CRC-32 of the data                                                |
| `gzipReadFile(string path, Vector<byte>& out) -> bool`                 | Reads a whole file                                                |
| `gzipWriteFile(string path, const Vector<byte>& data) -> bool`         | Writes (replaces) a file                                          |
| `gzipBytesOf(const String& text) -> Vector<byte>`                      | The bytes of a string                                             |

Errors are reported through the `error` parameter and the `bool` result, so the messages can carry details.

## Notes

- The compressor trades ratio for simplicity: it finds repeats within a 32 KiB window, but does not build optimized
  Huffman tables, so the output is typically 10 to 25 % larger than that of `gzip -9`.
- Always pass `maxSize` for untrusted input, otherwise a small archive can expand to gigabytes.
