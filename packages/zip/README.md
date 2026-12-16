# zip

Create and extract [zip](https://pkware.cachefly.net/webdocs/casestudies/APPNOTE.TXT) archives, written in Spice. The
DEFLATE coder comes from the [`gzip`](../gzip) package, so it needs no `zlib`.

- Reading of archives from `zip`, Info-ZIP, Python, Java, Windows Explorer and others: methods stored and deflate, UTF-8
  names, entries with data descriptors, Unix permissions, DOS modification times
- Writing of archives that every unzip tool opens; files are deflated unless that does not make them smaller
- CRC-32 and size verification of every file, and a limit for the total unpacked size, as protection against zip bombs
- Directory helpers that pack a folder and extract an archive, with protection against path traversal ("zip slip")

Not supported: encryption, ZIP64 (archives or files of 4 GiB or more, 65535 entries or more), multi-disk archives and
other compression methods (bzip2, LZMA, ...). Symbolic links in an archive are skipped.

## Installation

```toml
[dependencies]
zip = "^0.1.0"
```

```spice
import "spice_packages/zip/zip";
```

Spice Shaker installs `gzip` as a dependency.

## Quick start

```spice
import "spice_packages/zip/zip";

f<int> main() {
    String error;

    // Pack ./project into project.zip
    if !zipPackDirectory("project", "project.zip", error) {
        printf("Packing failed: %s\n", error.getRaw());
        return 1;
    }

    // Extract it, with a limit of 100 MiB for the unpacked data
    if !zipExtract("project.zip", "restored", error, 104857600l) {
        printf("Extracting failed: %s\n", error.getRaw());
        return 1;
    }
    return 0;
}
```

In memory:

```spice
import "std/data/vector";
import "spice_packages/zip/zip";

f<int> main() {
    Vector<byte> content;
    content.pushBack(cast<byte>(65));
    Vector<ZipEntry> entries;
    entries.pushBack(zipFile(String("hello.txt"), content));

    Vector<byte> archive;
    String error;
    if !zipPack(entries, archive, error) { return 1; }

    Vector<ZipEntry> read;
    if !zipUnpack(archive, read, error) { return 1; }
    printf("%s: %lu bytes\n", read[0].path.getRaw(), read[0].data.getSize());
    return 0;
}
```

## API

`ZipEntry` has the public fields `path`, `data`, `mode` (default `0644`), `mtime` (Unix time, stored with a resolution of
2 seconds from 1980 on) and `isDirectory`.

| Function                                                                    | Description                                              |
|-----------------------------------------------------------------------------|----------------------------------------------------------|
| `zipFile(const String& path, const Vector<byte>& data, int mode = 420) -> ZipEntry` | Creates a file entry                             |
| `zipDirectory(const String& path, int mode = 493) -> ZipEntry`              | Creates a directory entry                                |
| `zipPack(entries, out, error) -> bool`                                      | Writes an archive                                        |
| `zipUnpack(data, entries, error, maxSize = 0l) -> bool`                     | Reads an archive; `maxSize` limits the total unpacked size |
| `zipIsSafePath(const String& path) -> bool`                                 | Relative, no `..` component, no backslash or drive letter |
| `zipPackDirectory(string sourceDir, string archivePath, String& error) -> bool` | Packs a directory with all its contents              |
| `zipExtract(string archivePath, string destDir, String& error, unsigned long maxSize = 0l) -> bool` | Extracts an archive into a directory |

## Behavior

- `zipPackDirectory` stores entries relative to the directory, with the mode `0644` (`0755` if executable) and the
  timestamp 1980-01-01, so the same input gives the same archive. Symbolic links are followed for files and stored as
  empty directories for directories.
- `zipExtract` checks all paths first: an absolute path or a `..` component fails the extraction before anything is
  written. Existing files are overwritten. Only the permission bits rwxrwxrwx are applied.
- `zipUnpack` returns the paths as stored in the archive. Check them with `zipIsSafePath` before writing to disk.
- Set `maxSize` for untrusted archives.
