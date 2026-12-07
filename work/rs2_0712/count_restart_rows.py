"""RS2 (read only): count the rows of src/asi/TruMenu/TruMenu.switches.txt per plugin and "when" column
(live / restart / live-if), with the group key of each restart row. Usage from the repository root:
  ../bin/pyt -t 110 work/rs2_0712/count_restart_rows.py [src/asi/TruMenu/TruMenu.switches.txt]
"""
import sys
from collections import OrderedDict


def main(argv):
    path = argv[0] if argv else 'src/asi/TruMenu/TruMenu.switches.txt'
    counts = OrderedDict()
    groups = OrderedDict()
    group = '-'
    total = 0
    with open(path, encoding='utf-8') as f:
        for number, line in enumerate(f, 1):
            line = line.rstrip('\r\n')
            if not line.strip() or line.lstrip().startswith('#'):
                continue
            cols = [c.strip() for c in line.split('|')]
            if cols[0] == 'group':
                group = cols[1]
                continue
            if len(cols) < 9:
                print('line %d: too few columns' % number)
                continue
            plugin, when = cols[0], cols[6]
            kind = 'live-if' if when.startswith('live-if') else when
            counts.setdefault(plugin, OrderedDict((k, 0) for k in ('live', 'restart', 'live-if')))
            counts[plugin][kind] = counts[plugin].get(kind, 0) + 1
            total += 1
            if kind != 'live':
                groups.setdefault((plugin, group), []).append('%s.%s' % (cols[1], cols[2]))
    print('rows %d' % total)
    for plugin, c in counts.items():
        print('%-16s live %3d  restart %3d  live-if %3d' % (plugin, c['live'], c['restart'], c['live-if']))
    sums = [sum(c[k] for c in counts.values()) for k in ('live', 'restart', 'live-if')]
    print('%-16s live %3d  restart %3d  live-if %3d' % ('sum', sums[0], sums[1], sums[2]))
    for (plugin, group), keys in groups.items():
        print('group %-14s %-16s %3d: %s' % (group, plugin, len(keys), ', '.join(keys)))


if __name__ == '__main__':
    main(sys.argv[1:])
