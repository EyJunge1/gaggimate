import csv
import json
import sys


def export(shot, output):
    phases = {p['phaseNumber']: p.get('phaseName') for p in shot.get('phaseTransitions', []) if 'phaseNumber' in p}
    writer = csv.writer(output)
    writer.writerow(['milliseconds', 'phase', 'current_temp', 'target_temp', 'pressure', 'flow'])
    for sample in shot['samples']:
        writer.writerow([sample['t'], phases.get(sample.get('phaseNumber')), sample['ct'],
                         sample['tt'], sample['cp'], sample['fl']])


if __name__ == '__main__':
    with open('shot-20.json', encoding='utf-8') as file:
        sys.stdout.reconfigure(newline='')
        export(json.load(file), sys.stdout)
