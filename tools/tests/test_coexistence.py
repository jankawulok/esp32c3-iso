"""Cross-check phase-orbit model against direct interval enumeration."""
import importlib.util
from pathlib import Path
import unittest

spec=importlib.util.spec_from_file_location('coexistence',Path(__file__).parents[1]/'analyze_coexistence.py')
model=importlib.util.module_from_spec(spec)
spec.loader.exec_module(model)

class CoexistenceTests(unittest.TestCase):
    def test_exhaustive_small_periods(self):
        for period in (8,10,12):
            for reservation in range(1,period+1):
                for interval in (3,5,8,10,12,20):
                    for duration in (1,2,4):
                        for guard in (0,1):
                            actual=model.analyze(period,reservation,interval,duration,guard)
                            direct=[]
                            for start in range(period):
                                phases=[(start+i*interval)%period for i in range(period)]
                                if all(reservation+guard <= x and x+duration <= period-guard for x in phases):
                                    direct.append(start)
                            self.assertEqual(actual['safe_start_phases_on_1us_grid'],len(direct))
                            self.assertEqual(actual['first_safe_phase_us'],min(direct) if direct else None)
    def test_current_profile(self):
        self.assertEqual(model.analyze(10000,9000,30000,500,0)['safe_start_phases_on_1us_grid'],501)
        self.assertEqual(model.analyze(10000,9000,48750,500,0)['safe_start_phases_on_1us_grid'],0)
        self.assertEqual(model.analyze(10000,9000,30000,1000,1)['safe_start_phases_on_1us_grid'],0)
    def test_invalid(self):
        for args in ((0,1,1,1,0),(10,11,1,1,0),(10,1,0,1,0),(10,1,1,0,0),(10,1,1,1,-1)):
            with self.assertRaises(ValueError): model.analyze(*args)

if __name__=='__main__': unittest.main()
