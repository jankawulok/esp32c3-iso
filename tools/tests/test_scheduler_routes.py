import importlib.util
from pathlib import Path
import unittest

spec = importlib.util.spec_from_file_location('routes', Path(__file__).parents[1] / 'check_scheduler_routes.py')
routes = importlib.util.module_from_spec(spec)
spec.loader.exec_module(routes)


class RouteCaptureTests(unittest.TestCase):
    header = 'I (1) c3_sched_routes: IP=3fc00000 modules=3fc01000 timer_setter=400014cc advisory=1\n'
    row = 'I (2) c3_sched_routes: offset=6b0 target=4002fd00\n'

    def test_last_capture_is_not_merged(self):
        observed = routes.capture(self.header + self.row + self.header)
        self.assertEqual(observed['targets'], {})
        with self.assertRaises(ValueError):
            routes.compare(observed, [dict(offset=0x6b0, symbol='insert')], {})

    def test_duplicate_and_orphan_refused(self):
        for text in (self.row, self.header + self.row * 2, ''):
            with self.assertRaises(ValueError):
                routes.capture(text)

    def test_matching_overrides_and_unresolved(self):
        observed = routes.capture(self.header + self.row)
        inv = [dict(offset=0x6b0, symbol='insert')]
        symbols = {'insert': 0x4002fd00, 'alias': 0x4002fd00,
                   'r_rwip_timer_hus_set': 0x400014cc}
        result = routes.compare(observed, inv, symbols)
        self.assertEqual([r['classification'] for r in result], ['MATCH', 'MATCH'])
        symbols['insert'] = 0x4002fd02
        self.assertEqual(routes.compare(observed, inv, symbols)[0]['classification'], 'DIFFERENT')
        self.assertEqual(routes.compare(observed, inv, {})[0]['classification'], 'UNRESOLVED')
        observed['targets'][0x6b0] = 1
        self.assertEqual(routes.compare(observed, inv, symbols)[0]['classification'], 'INVALID')

    def test_incompatible_inventory(self):
        observed = routes.capture(self.header + self.row)
        for inv in ([], [dict(offset=0x6b4, symbol='remove')],
                    [dict(offset=0x6b0, symbol='x')] * 2):
            with self.assertRaises(ValueError):
                routes.compare(observed, inv, {})


if __name__ == '__main__':
    unittest.main()
