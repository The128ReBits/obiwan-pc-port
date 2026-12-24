"""Report of a TAS playback, or the comparison of two of the same recording.

    python informe.py <playback folder> [<other playback folder>]

The time of a frame is the host's, without the wait that keeps the recorded
pace. Two playbacks are compared by recorded time, so each line is the same
moment of the game in both.
"""
import csv
import glob
import os
import sys

WINDOW = 10.0  # seconds of the recording per line


def load(folder):
    segs = {}
    for path in sorted(glob.glob(os.path.join(folder, 'tas-seg*.csv'))):
        rows, at = [], 0.0
        with open(path, newline='') as f:
            for r in csv.DictReader(f):
                try:
                    work = max(float(r['host_ms']) - float(r['wait_ms']), 0.001)
                    rows.append((at, work, int(r['seed_ok']), int(r['world_ok']),
                                 int(r['clock_dev']), int(r['pad_dev'])))
                    at += float(r['rec_ms']) / 1000.0
                except (TypeError, ValueError):
                    break  # the last line of a run that was killed
        if rows:
            segs[int(path[-7:-4])] = rows
    return segs


def fps(works):
    return 1000.0 * len(works) / sum(works)


def low(works, share=0.01):
    worst = sorted(works, reverse=True)[:max(1, int(len(works) * share))]
    return fps(worst)


def sync(rows):
    """(share of frames that match, recorded second of the first that does not)"""
    bad = [r[0] for r in rows if not (r[2] and r[3])]
    return 1.0 - len(bad) / len(rows), bad[0] if bad else None


def windows(rows):
    out = {}
    for r in rows:
        out.setdefault(int(r[0] // WINDOW), []).append(r[1])
    return out


def clock(s):
    return '%d:%02d' % (s // 60, s % 60)


def report(folder, segs):
    print('\n%s' % folder)
    for n, rows in segs.items():
        works = [r[1] for r in rows]
        same, first = sync(rows)
        print('  tramo %d: %d fotogramas, %s de grabacion' % (n, len(rows), clock(rows[-1][0])))
        print('    media %.0f FPS, 1%% peor %.0f FPS, fotogramas por debajo de 100 FPS: %d'
              % (fps(works), low(works), sum(w > 10 for w in works)))
        print('    igual que la grabacion en el %.2f %% de los fotogramas%s; lecturas distintas: reloj %d, mando %d'
              % (same * 100, '' if first is None else ' (primera diferencia en %s)' % clock(first),
                 sum(r[4] for r in rows), sum(r[5] for r in rows)))
        if same < 0.99:
            print('    OJO: se ha desviado, no vale como medicion')


def compare(a, b):
    print('\nA contra B, mismo momento de la partida (FPS media / 1% peor)')
    for n in sorted(set(a) & set(b)):
        if len(a[n]) != len(b[n]):
            print('  tramo %d: OJO, no duran lo mismo (%d y %d fotogramas)' % (n, len(a[n]), len(b[n])))
        both = min(len(a[n]), len(b[n]))  # only the frames that both have
        wa, wb = windows(a[n][:both]), windows(b[n][:both])
        for w in sorted(set(wa) & set(wb)):
            fa, fb = fps(wa[w]), fps(wb[w])
            print('  tramo %d %6s  %5.0f /%5.0f   %5.0f /%5.0f   %+5.1f %%'
                  % (n, clock(w * WINDOW), fa, low(wa[w]), fb, low(wb[w]), (fb / fa - 1) * 100))
    for n in sorted(set(a) ^ set(b)):
        print('  tramo %d: solo esta en una de las dos' % n)


def main():
    if len(sys.argv) not in (2, 3):
        sys.exit(__doc__)
    runs = [(d, load(d)) for d in sys.argv[1:]]
    for d, segs in runs:
        if not segs:
            sys.exit('No hay tiempos de una repeticion en %s' % d)
        report(d, segs)
    if len(runs) == 2:
        compare(runs[0][1], runs[1][1])


if __name__ == '__main__':
    main()
