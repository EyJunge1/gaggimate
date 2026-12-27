import csv
import io
import unittest

from json2csv import export


class ExportTest(unittest.TestCase):
    def test_legacy_and_sparse_phases(self):
        sample = dict(t=1, ct=2, tt=3, cp=4, fl=5)
        for numbers in ([], [0, 2], [0, 2, 3]):
            shot = {'samples': [sample]}
            if numbers:
                shot['phaseTransitions'] = [dict(phaseNumber=n, phaseName=f'Phase, "{n}"') for n in numbers]
                shot['samples'] = [dict(sample, phaseNumber=i) for i in range(4)]
            output = io.StringIO(newline='')
            export(shot, output)
            rows = list(csv.reader(io.StringIO(output.getvalue())))[1:]
            self.assertEqual(len(rows), len(shot['samples']))
            for i, row in enumerate(rows):
                name = f'Phase, "{i}"' if i in numbers else ''
                self.assertEqual(row, ['1', name, '2', '3', '4', '5'])


if __name__ == '__main__':
    unittest.main()
