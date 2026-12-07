"""Read-only: the achievement pictures of an Xbox 360 spa.bin (XDBF) - which image entry belongs to which achievement,
its format and size (night package ERF-A, plan 5.1b B2: can the TruMenu toast show the Xbox achievement pictures?).

Prints, per file: XDBF header, entry count per namespace, and one row per achievement: Xbox id, gamerscore, image id,
whether that image entry exists, format (PNG magic), width x height (PNG IHDR), bytes, md5 (first 8 hex digits, to
compare two files) and the English label. Then the image entries no achievement uses (title / dashboard pictures).
Writes nothing; the pictures stay in the owner's own Xbox package (never copied into the repository).

Usage (from the repository root):
  ../bin/pyt -t 110 work/erfa_0612/spa_list.py SPA.bin [SPA2.bin ...]
"""
import sys, os, struct, hashlib
sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', '..', 'tools'))
from proto_dlc_compare import xdbf, spa_info

PNG_MAGIC = b'\x89PNG\r\n\x1a\n'


def picture_info(data):
    """(format, width, height) of one image entry; PNG only, anything else is reported by its first bytes."""
    if data[:8] != PNG_MAGIC:
        return ('other:' + data[:4].hex(), 0, 0)
    if data[12:16] != b'IHDR':
        return ('png-no-ihdr', 0, 0)
    width, height = struct.unpack_from('>II', data, 16)
    return ('png', width, height)


def header_line(path, raw):
    magic, version, table_len, entry_count, free_len, free_count = struct.unpack_from('>4sIIIII', raw, 0)
    return ('%s: %d bytes, %s version 0x%x, entry table %d (used %d), free table %d (used %d), data at 0x%x'
            % (os.path.basename(path), len(raw), magic.decode('ascii', 'replace'), version, table_len, entry_count,
               free_len, free_count, 0x18 + table_len * 18 + free_len * 8))


def list_file(path):
    raw = open(path, 'rb').read()
    print(header_line(path, raw))
    entries = xdbf(raw)
    images = {eid: data for ns, eid, data in entries if ns == 2}
    info = spa_info(path)
    english = info['strings'].get(1, {})
    by_ns = {}
    for ns, _, _ in entries:
        by_ns[ns] = by_ns.get(ns, 0) + 1
    print('  entries by namespace (1 metadata, 2 images, 3 strings): %s; title id %s; %d achievements, %d G; '
          '%d images; languages %s' % (dict(sorted(by_ns.items())), info.get('title_id'), len(info['ach']),
                                        sum(a[5] for a in info['ach']), len(images), sorted(info['strings'])))
    print('  %3s %4s %10s %-5s %-12s %9s %7s %-8s %s' % ('id', 'G', 'image id', 'there', 'format', 'w x h', 'bytes',
                                                         'md5', 'label (en)'))
    used = set()
    for aid, label, _, _, image_id, score in info['ach']:
        used.add(image_id)
        data = images.get(image_id)
        if data is None:
            print('  %3d %4d %10d %-5s' % (aid, score, image_id, 'no'))
            continue
        kind, width, height = picture_info(data)
        print('  %3d %4d %10d %-5s %-12s %4dx%-4d %7d %-8s %s' % (aid, score, image_id, 'yes', kind, width, height,
                                                                   len(data), hashlib.md5(data).hexdigest()[:8],
                                                                   english.get(label, '?')))
    for image_id in sorted(set(images) - used):
        kind, width, height = picture_info(images[image_id])
        print('  --- %4s %10d %-5s %-12s %4dx%-4d %7d %-8s (no achievement: title / dashboard picture)'
              % ('', image_id, 'yes', kind, width, height, len(images[image_id]),
                 hashlib.md5(images[image_id]).hexdigest()[:8]))


def main(argv):
    if not argv:
        sys.exit(__doc__)
    for path in argv:
        list_file(path)


if __name__ == '__main__':
    main(sys.argv[1:])
