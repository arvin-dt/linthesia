"""The network of AMT-APC, which hears a song and makes a piano cover of it.

After hFT-Transformer (Sony, MIT) and AMT-APC (Copyright (c) 2024 komiya, MIT):
https://github.com/sony/hFT-Transformer, https://github.com/misya11p/amt-apc
The weights aren't part of the game. They come from a model that's CC BY-NC-SA
(Sony, and the MAESTRO dataset), so they aren't for commercial use.

The same weights give the same notes. It only computes what is used, in pieces
that fit into the caches of a processor.
"""

import torch
from torch import nn
from torch.nn import functional as F

MARGIN, FRAMES, BINS, KEYS, VELOCITIES = 32, 512, 256, 88, 128
CHANNELS, KERNEL, WIDTH, HEADS, INNER, LAYERS, STYLE = 4, 5, 256, 4, 512, 3, 24
LOWEST, SILENT, RATE, HOP = 21, -18.0, 16000, 256

# The middle one of its three styles
STYLE_VECTOR = [
    0.022237, 0.047618, 0.117995, 0.296592, 0.336669, 0.140187, 0.033596, 0.005105,
    0.014441, 0.10553, 0.188177, 0.177949, 0.21814, 0.224786, 0.060553, 0.010424,
    0.019531, 0.019618, 0.085558, 0.358866, 0.38697, 0.114398, 0.012769, 0.002289,
]


class Attention(nn.Module):
    def __init__(self):
        super().__init__()
        self.fc_q, self.fc_k, self.fc_v, self.fc_o = (nn.Linear(WIDTH, WIDTH) for _ in range(4))

    def forward(self, query, source):
        n = len(query)
        q, k, v = (x.view(n, -1, HEADS, WIDTH // HEADS).transpose(1, 2)
                   for x in (self.fc_q(query), self.fc_k(source), self.fc_v(source)))
        x = F.scaled_dot_product_attention(q, k, v)
        return self.fc_o(x.transpose(1, 2).reshape(n, -1, WIDTH))


class Forward(nn.Module):
    def __init__(self):
        super().__init__()
        self.fc_1, self.fc_2 = nn.Linear(WIDTH, INNER), nn.Linear(INNER, WIDTH)

    def forward(self, x):
        return self.fc_2(torch.relu(self.fc_1(x)))


class Layer(nn.Module):
    """Looks at itself, at what was heard, or first at one and then the other"""

    def __init__(self, itself, heard):
        super().__init__()
        self.layer_norm = nn.LayerNorm(WIDTH)
        if itself:
            self.self_attention = Attention()
        if heard:
            self.encoder_attention = Attention()
        self.positionwise_feedforward = Forward()
        self.itself, self.heard = itself, heard

    def forward(self, x, heard=None):
        if self.itself:
            x = self.layer_norm(x + self.self_attention(x, x))
        if self.heard:
            x = self.layer_norm(x + self.encoder_attention(x, heard))
        return self.layer_norm(x + self.positionwise_feedforward(x))


class Encoder(nn.Module):
    def __init__(self):
        super().__init__()
        self.conv = nn.Conv2d(1, CHANNELS, kernel_size=(1, KERNEL))
        self.tok_embedding_freq = nn.Linear(CHANNELS * (2 * MARGIN + 1 - (KERNEL - 1)), WIDTH)
        self.pos_embedding_freq = nn.Embedding(BINS, WIDTH)
        self.layers_freq = nn.ModuleList([Layer(True, False) for _ in range(LAYERS)])

    def forward(self, x):
        n = len(x)
        x = self.conv(x.unsqueeze(1)).permute(0, 2, 1, 3).reshape(n, BINS, -1)
        x = self.tok_embedding_freq(x) * WIDTH ** 0.5 + self.pos_embedding_freq.weight
        for layer in self.layers_freq:
            x = layer(x)
        return x


class Decoder(nn.Module):
    def __init__(self):
        super().__init__()
        self.pos_embedding_freq = nn.Embedding(KEYS, WIDTH)
        self.layer_zero_freq = Layer(False, True)
        self.layers_freq = nn.ModuleList([Layer(True, True) for _ in range(LAYERS - 1)])
        self.pos_embedding_time = nn.Embedding(FRAMES, WIDTH)
        self.layers_time = nn.ModuleList([Layer(True, False) for _ in range(LAYERS)])
        self.fc_onset_time, self.fc_mpe_time = nn.Linear(WIDTH, 1), nn.Linear(WIDTH, 1)
        self.fc_velocity_time = nn.Linear(WIDTH, VELOCITIES)

    def keys(self, heard):
        x = self.layer_zero_freq(self.pos_embedding_freq.weight.expand(len(heard), -1, -1), heard)
        for layer in self.layers_freq:
            x = layer(x, heard)
        return x

    def times(self, x):
        x = x * WIDTH ** 0.5 + self.pos_embedding_time.weight
        for layer in self.layers_time:
            x = layer(x)
        return (torch.sigmoid(self.fc_onset_time(x)).squeeze(-1), torch.sigmoid(self.fc_mpe_time(x)).squeeze(-1),
                self.fc_velocity_time(x).argmax(-1))


class Cover(nn.Module):
    def __init__(self):
        super().__init__()
        self.encoder, self.decoder = Encoder(), Decoder()
        self.fc_sv = nn.Linear(STYLE, WIDTH)
        self.gate_sv = nn.Sequential(nn.Linear(WIDTH, WIDTH), nn.ReLU(), nn.Linear(WIDTH, WIDTH), nn.Sigmoid())

    def load(self, path):
        wanted = self.state_dict()
        saved = torch.load(path, map_location="cpu", weights_only=True)
        # It also has what isn't computed here, but nothing may be missing
        self.load_state_dict({k: saved[k] for k in wanted})
        return self.eval()

    def forward(self, spec, piece=32):
        """Onset, frame and velocity of each frame and key, of the margins and frames of a segment"""
        style = self.fc_sv(torch.tensor(STYLE_VECTOR))
        windows = spec.T.unfold(1, 2 * MARGIN + 1, 1).transpose(0, 1)
        parts = []
        for at in range(0, FRAMES, piece):
            h = self.encoder(windows[at:at + piece].contiguous())
            z = self.gate_sv(h)
            parts.append(self.decoder.keys(z * h + (1 - z) * style))
        x = torch.cat(parts).transpose(0, 1)
        out = [self.decoder.times(x[at:at + 11]) for at in range(0, KEYS, 11)]
        return tuple(torch.cat(o).T for o in zip(*out))


def spectrum(audio, rate):
    import torchaudio

    wave = torch.from_numpy(audio.mean(1))
    wave = torchaudio.transforms.Resample(rate, RATE)(wave)
    mel = torchaudio.transforms.MelSpectrogram(sample_rate=RATE, n_fft=2048, win_length=2048, hop_length=HOP,
                                               pad_mode="constant", n_mels=BINS, norm="slaney")(wave)
    return torch.log(mel + 1e-8).T


def find_notes(onset, frame, velocity):
    """(start, end, pitch, velocity) of the peaks of onset, while frame goes on"""
    notes = []
    step = HOP / RATE
    for key in range(KEYS):
        on, held, loud = onset[:, key].tolist(), frame[:, key].tolist(), velocity[:, key].tolist()
        count = len(on)
        peaks = []
        for i in range(count):
            if on[i] < 0.5:
                continue
            # Higher than what's beside it, where that's the same for a while too
            a, b = i - 1, i + 1
            while a >= 0 and on[a] == on[i]:
                a -= 1
            while b < count and on[b] == on[i]:
                b += 1
            if (a >= 0 and on[a] > on[i]) or (b < count and on[b] > on[i]):
                continue
            at = i * step
            if 0 < i < count - 1 and on[i - 1] != on[i + 1]:
                # Between frames, as the neighbours tell
                if on[i - 1] > on[i + 1]:
                    at -= step * 0.5 * (on[i - 1] - on[i + 1]) / (on[i] - on[i + 1])
                else:
                    at += step * 0.5 * (on[i + 1] - on[i - 1]) / (on[i] - on[i - 1])
            peaks.append((i, at))
        for n, (i, at) in enumerate(peaks):
            stop, end = (peaks[n + 1][0], peaks[n + 1][1]) if n + 1 < len(peaks) else (count, (count - 1) * step)
            for j in range(i + 1, stop):
                if held[j] < 0.5:
                    end = j * step
                    break
            # Shorter ones are rarely meant
            if loud[i] > 0 and end - at >= 0.08:
                notes.append((at, end, key + LOWEST, loud[i]))
    return sorted(notes, key=lambda n: (n[0], n[2]))


def make_cover(audio, rate, weights, progress):
    model = Cover().load(weights)
    with torch.inference_mode():
        spec = spectrum(audio, rate)
        count = -(-len(spec) // FRAMES)
        padded = torch.full((MARGIN + count * FRAMES + MARGIN, BINS), SILENT)
        padded[MARGIN:MARGIN + len(spec)] = spec
        parts = []
        for n in range(count):
            parts.append(model(padded[n * FRAMES:(n + 1) * FRAMES + 2 * MARGIN]))
            progress((n + 1) / count)
        return find_notes(*(torch.cat(p) for p in zip(*parts)))
