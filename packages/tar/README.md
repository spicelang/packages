# tar

Read and write [tar](https://www.gnu.org/software/tar/manual/html_node/Standard.html) archives, written in Spice.
Archives are `Vector<byte>` in memory; compress them with the `gzip` package, or use `targz` to pack and extract
directories directly.

- Writing of POSIX ustar archives, including long paths (name and prefix fields)
- Reading of ustar, v7, GNU long names (`L`) and pax headers (`path`, `size`), as created by GNU tar, bsdtar and Python
- Checksum verification and detection of truncated archives
- `tarIsSafePath` to guard against path traversal ("zip slip") when entries are written to disk

Entries other than regular files and directories (symbolic and hard links, devices, FIFOs) are skipped when reading.

## Installation

```toml
[dependencies]
tar = "^0.1.0"
```

```spice
import "spice_packages/tar/tar";
```

## Quick start

```spice
import "std/data/vector";
import "spice_packages/tar/tar";

f<int> main() {
    // Write
    Vector<byte> content;
    content.pushBack(cast<byte>(65));
    Vector<TarEntry> entries;
    entries.pushBack(tarDirectory(String("project")));
    entries.pushBack(tarFile(String("project/a.txt"), content));

    Vector<byte> archive;
    String error;
    if !tarPack(entries, archive, error) {
        printf("%s\n", error.getRaw());
        return 1;
    }

    // Read
    Vector<TarEntry> read;
    if !tarUnpack(archive, read, error) {
        printf("%s\n", error.getRaw());
        return 1;
    }
    for unsigned long i = 0l; i < read.getSize(); i++ {
        printf("%s (%lu bytes)\n", read[i].path.getRaw(), read[i].data.getSize());
    }
    return 0;
}
```

## API

`TarEntry` has the public fields `path`, `data`, `mode` (default `0644`), `mtime` and `isDirectory`.

| Function                                                                         | Description                                          |
|----------------------------------------------------------------------------------|------------------------------------------------------|
| `tarFile(const String& path, const Vector<byte>& data, int mode = 420) -> TarEntry` | Creates a file entry                              |
| `tarDirectory(const String& path, int mode = 493) -> TarEntry`                   | Creates a directory entry                            |
| `tarPack(entries, out, error) -> bool`                                           | Writes an archive; fails for paths or files that do not fit the ustar format |
| `tarUnpack(data, entries, error) -> bool`                                        | Reads an archive                                     |
| `tarIsSafePath(const String& path) -> bool`                                      | Relative, no `..` component, no backslash or drive letter |

`tarUnpack` returns the paths as stored in the archive (for example `./a.txt`). Check them with `tarIsSafePath` before
writing anything to disk.
