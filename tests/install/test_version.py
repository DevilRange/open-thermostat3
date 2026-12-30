"""Which version a build gets, and what is no release (firmware/version.sh)."""
import os
import pathlib
import shutil
import subprocess
import tempfile
import unittest

FIRMWARE = pathlib.Path(__file__).resolve().parent.parent.parent / 'firmware'
WITHOUT_OWN_SETTINGS = {**{name: value for name, value in os.environ.items() if not name.startswith('GIT_')}, 'GIT_CONFIG_GLOBAL': os.devnull, 'GIT_CONFIG_SYSTEM': os.devnull}


class Version(unittest.TestCase):
    def setUp(self):
        temporary = tempfile.TemporaryDirectory()
        self.addCleanup(temporary.cleanup)
        self.top = pathlib.Path(temporary.name)
        (self.top / 'firmware').mkdir()
        shutil.copy(FIRMWARE / 'version.sh', self.top / 'firmware')
        self.git('init', '-q')
        self.commit()

    def git(self, *arguments):
        command = ['git', '-C', self.top, '-c', 'user.name=test', '-c', 'user.email=test@localhost', *arguments]
        return subprocess.run(command, check=True, capture_output=True, text=True, env=WITHOUT_OWN_SETTINGS).stdout.strip()

    def commit(self):
        with open(self.top / 'file', 'a', encoding='utf-8') as file:
            file.write('more\n')
        self.git('add', '.')
        self.git('commit', '-q', '-m', 'one')

    def version(self, *arguments, folder=None):
        done = subprocess.run([(folder or self.top) / 'firmware/version.sh', *arguments], capture_output=True, text=True, check=False, env=WITHOUT_OWN_SETTINGS)
        return done.returncode, done.stdout.strip(), done.stderr.strip()

    def assert_no_release(self, words):
        code, number, said = self.version('--release')
        self.assertEqual((code, number), (1, ''))
        self.assertRegex(said, f'^No release: .*{words}')

    def test_every_other_build_has_its_commit(self):
        commit = self.git('rev-parse', '--short', 'HEAD')
        self.assertEqual(self.version(), (0, commit, ''))
        self.git('tag', '0.9.0')
        self.assertEqual(self.version(), (0, commit, ''))
        (self.top / 'file').write_text('changed', encoding='utf-8')
        self.assertEqual(self.version(), (0, commit + '-dirty', ''))

    def test_a_release_has_the_number_of_its_tag(self):
        for number, options in (('0.9.0', ()), ('10.20.30', ('-a', '-m', 'with a text'))):
            with self.subTest(number):
                self.commit()
                self.git('tag', *options, number)
                self.assertEqual(self.version('--release'), (0, number, ''))

    def test_a_working_copy_beside_the_first_one_and_a_shallow_one(self):
        self.git('tag', '0.9.0')
        self.git('worktree', 'add', '-q', '--detach', self.top / 'beside')
        self.git('clone', '-q', '--depth', '1', f'file://{self.top}', self.top / 'shallow')
        for name in ('beside', 'shallow'):
            with self.subTest(name):
                self.assertEqual(self.version('--release', folder=self.top / name), (0, '0.9.0', ''))

    def test_no_release_with_any_change(self):
        self.git('tag', '0.9.0')
        (self.top / 'new').touch()
        self.assert_no_release('1 changed or new files, the first: new$')
        (self.top / 'new').unlink()
        (self.top / 'file').write_text('changed', encoding='utf-8')
        self.assert_no_release('1 changed or new files, the first: file$')
        self.git('add', '.')
        self.assert_no_release('1 changed or new files, the first: file$')

    def test_no_release_without_the_tag_on_exactly_this_commit(self):
        self.assert_no_release('has no tag')
        self.git('tag', '0.9.0')
        self.commit()
        self.assert_no_release('has no tag')

    def test_no_release_with_a_tag_of_another_form(self):
        for name in ('v0.9.0', '0.9', '0.9.0-rc1', '0.9.0.1', 'first'):
            with self.subTest(name):
                self.git('tag', name)
                self.assert_no_release(f'the tag {name} is not a number')
                self.git('tag', '-d', name)

    def test_an_archive_without_git(self):
        shutil.rmtree(self.top / '.git')
        for arguments in ((), ('--release',)):
            code, number, said = self.version(*arguments)
            self.assertEqual((code, number), (1, ''))
            self.assertRegex(said, 'Get the source with git clone')

    def test_no_release_with_two_tags(self):
        self.git('tag', '0.9.0')
        self.git('tag', '0.9.1')
        self.assert_no_release('more than one tag: 0.9.0 0.9.1$')

    def test_only_the_whole_house_is_released(self):
        for arguments in (('compare', '--release'), ('house', '--release', 'app')):
            with self.subTest(arguments):
                done = subprocess.run([FIRMWARE / 'build.sh', *arguments], capture_output=True, text=True, check=False)
                self.assertEqual((done.returncode, done.stderr), (2, 'No release: only the whole variant house is released\n'))
