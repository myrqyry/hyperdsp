import importlib.util
import tempfile
import unittest
from pathlib import Path

root=Path(__file__).resolve().parents[1]
spec=importlib.util.spec_from_file_location("neural_model",root/"tools/neural-model.py")
m=importlib.util.module_from_spec(spec);spec.loader.exec_module(m)
class Model(unittest.TestCase):
    def test_roundtrip(self):
        for kind in m.GATES:
            for hidden,layers in ((1,1),(4,2),(32,4)):
                with tempfile.TemporaryDirectory() as tmp:
                    count=sum(n for _,n in m.shapes(kind,hidden,layers))
                    model=(kind,hidden,layers,[0.125]*count)
                    p=Path(tmp)/"test.hnn";m.save_hnn(p,model)
                    self.assertEqual(m.read_hnn(p),model)
                    with self.assertRaises(FileExistsError):m.save_hnn(p,model)
    def test_import_data_only(self):
        with tempfile.TemporaryDirectory() as tmp:
            p=Path(tmp)/"input.h"
            p.write_text("class Rnn_1_1 {}; l0.Wih << 1; l0.Whh << .5; l0.bih << 0; l0.bhh << 0; l0.htn1 << 0; f.A << 1; f.b << 0;")
            self.assertEqual(m.import_header(p),("rnn",1,1,[1,.5,0,0,1,0]))
            p.write_text(p.read_text().replace("htn1 << 0","htn1 << 1"))
            with self.assertRaises(ValueError):m.import_header(p)
    def test_bad(self):
        with tempfile.TemporaryDirectory() as tmp:
            p=Path(tmp)/"bad.hnn"
            for text in ("HNN1 gru 48000 999 1","HNN1 rnn 44100 1 1 0 0 0 0 0 0","HNN1 rnn 48000 1 1 0 0 0 nan 0 0","HNN1 rnn 48000 1 1 0 0 0 0 0 0 extra"):
                p.write_text(text)
                with self.assertRaises(ValueError):m.read_hnn(p)
if __name__=="__main__":unittest.main()
