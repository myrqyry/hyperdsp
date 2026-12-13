# NNComp model parameters

Source: https://github.com/michaelholmes4/NNComp (MIT, Michael Holmes). Only the following checked-in model parameters are reproduced, not Eigen, iPlug2, training recordings or externally hosted checkpoints. No specific physical device identity is claimed. The upstream README recommends 48 kHz.

- [Plugin/pretrained_models/rnn-8-1.h](https://github.com/michaelholmes4/NNComp/blob/56b4462b96565262302954c45518e34c9bb8a851/Plugin/pretrained_models/rnn-8-1.h) — Git blob b69672dd001cf1c3ef2eedc60008313886f13431
- [Plugin/pretrained_models/gru-8-1.h](https://github.com/michaelholmes4/NNComp/blob/56b4462b96565262302954c45518e34c9bb8a851/Plugin/pretrained_models/gru-8-1.h) — Git blob cc02d077a558fdd951f30b1ff2cb37724a11fa1c
- [Plugin/pretrained_models/lstm-8-1.h](https://github.com/michaelholmes4/NNComp/blob/56b4462b96565262302954c45518e34c9bb8a851/Plugin/pretrained_models/lstm-8-1.h) — Git blob 4615bcad18339c655e92d34b6ac82506f3f6ed38

The numeric arrays use row-major matrices as written by Eigen's comma initializer. Gate order RNN h; GRU r,z,n; LSTM i,f,g,o. See LICENSE. Conversion does not execute source headers. Inference implementation in HyperDSP is original.
