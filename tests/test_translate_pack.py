import contextlib
import importlib.util
import io
import json
import pathlib
import tempfile
import unittest
from unittest import mock

spec = importlib.util.spec_from_file_location('translate_pack', pathlib.Path(__file__).parents[1] / 'tools/translate_pack.py')
m = importlib.util.module_from_spec(spec)
spec.loader.exec_module(m)

class TranslationTests(unittest.TestCase):
    def test_validate_placeholders_and_breaks(self):
        self.assertEqual(m.validate('Volume {0}', 'Volumen {0}'), [])
        self.assertTrue(m.validate('Volume {0}', 'Volumen'))
        self.assertTrue(m.validate('Play', ''))
        self.assertTrue(m.validate('One\\nTwo', 'Uno Dos'))

    def test_preserves_keys(self):
        pack = m.build_pack([('STR_PLAY', 'Play')], 'Spanish', lambda text, language: 'Reproducir')
        self.assertEqual(pack, [('STR_PLAY', 'Reproducir')])

    def test_prompt_includes_player_context(self):
        prompt = m.make_prompt('Playing', 'Spanish', 'STR_PLAYING', 'Shared words')
        self.assertIn('portable music player', prompt)
        self.assertIn('STR_PLAYING', prompt)
        self.assertIn('Shared words', prompt)
        self.assertTrue(prompt.endswith('\\n\\n\\nPlaying'.replace('\\n', '\n')))

    def test_retries_invalid_placeholders(self):
        calls = []
        def translate(text, language, key, feedback):
            calls.append(feedback)
            return 'Conectar {0}' if len(calls) == 1 else 'Conectar'
        self.assertEqual(m.translate_entry('Connect', 'Spanish', 'STR_CONNECT', translate), 'Conectar')
        self.assertIn('placeholders differ', calls[1])

    def test_fails_after_invalid_retries(self):
        with self.assertRaises(ValueError):
            m.translate_entry('Connect', 'Spanish', 'STR_CONNECT', lambda *args: 'Conectar {0}')

    def test_checkpoint_binds_source_and_language(self):
        source = [('STR_PLAY', 'Play')]
        token = m.checkpoint_token(source, 'Spanish', 'translategemma:27b')
        self.assertNotEqual(token, m.checkpoint_token([('STR_PLAY', 'Playing')], 'Spanish', 'translategemma:27b'))
        self.assertNotEqual(token, m.checkpoint_token(source, 'French', 'translategemma:27b'))

    def test_prompt_omits_unrelated_placeholder_notes(self):
        prompt = m.make_prompt('Slot 1', 'Portuguese', 'STR_EQ_SLOT_1', 'Equalizer. {0} is a slot number')
        self.assertNotIn('{0}', prompt)
        self.assertIn('Equalizer', prompt)

    def test_resume_rejects_empty_checkpoint_file_cleanly(self):
        with tempfile.TemporaryDirectory() as directory:
            root = pathlib.Path(directory)
            source = root / 'en.txt'
            output = root / 'es.txt'
            source.write_text('STR_PLAY = Play\n', encoding='utf-8')
            output.write_text('', encoding='utf-8')
            stderr = io.StringIO()
            with contextlib.redirect_stderr(stderr):
                code = m.main(['--input', str(source), '--output', str(output), '--resume'])
            self.assertEqual(code, 1)
            self.assertIn('checkpoint does not match', stderr.getvalue())

    def test_resume_continues_from_header_only_checkpoint_file(self):
        with tempfile.TemporaryDirectory() as directory:
            root = pathlib.Path(directory)
            source = root / 'en.txt'
            output = root / 'es.txt'
            source.write_text('STR_PLAY = Play\n', encoding='utf-8')
            token = m.checkpoint_token([('STR_PLAY', 'Play')], 'Spanish', 'translategemma:27b')
            output.write_text(f'# checkpoint: {token}\n# Machine translated; review all entries before release.\n',
                              encoding='utf-8')

            class FakeResponse:
                def __enter__(self):
                    return io.BytesIO(json.dumps({'response': 'Reproducir'}).encode('utf-8'))

                def __exit__(self, *args):
                    return False

            stdout = io.StringIO()
            with mock.patch.object(m.urllib.request, 'urlopen', return_value=FakeResponse()), \
                 contextlib.redirect_stdout(stdout):
                code = m.main(['--input', str(source), '--output', str(output), '--resume'])
            self.assertEqual(code, 0)
            self.assertIn('STR_PLAY = Reproducir\n', output.read_text(encoding='utf-8'))
