"""Failure-inject the real release publisher without making network requests."""
import copy
import importlib.util
import json
import os
from pathlib import Path
import shutil
import sys
import tempfile
import unittest

sys.dont_write_bytecode = True
ROOT = Path(sys.argv[1]).resolve()
sys.argv = sys.argv[:1]
spec = importlib.util.spec_from_file_location("release", ROOT / "packaging/Release.py")
release = importlib.util.module_from_spec(spec)
spec.loader.exec_module(release)


def release_workflow_text():
    # Until a maintainer installs it, the fork's release workflow is staged in
    # .github/pending-workflows/ (see the README there); test that copy while it exists.
    staged = ROOT / ".github/pending-workflows/ReleaseBuilds.yml"
    installed = ROOT / ".github/workflows/ReleaseBuilds.yml"
    return (staged if staged.exists() else installed).read_text()


class FakeGitHub:
    def __init__(self, failure=None, existing=False):
        self.failure = failure
        self.calls = []
        self.draft = existing
        self.public = False
        self.assets = []    # the draft's asset list, as "release view" reports it
        self.files = {}     # asset name -> uploaded bytes on disk, for "release download"
        self.body = "Existing notes"

    def accept(self, file):
        self.files[file.name] = file
        if file.name not in {asset["name"] for asset in self.assets}:
            self.assets.append({"name": file.name})

    def remove_asset(self, name):
        self.assets = [asset for asset in self.assets if asset["name"] != name]
        self.files.pop(name, None)

    def call(self, *args, optional=False):
        self.calls.append(args)
        command = args[1]
        if command == "view":
            return json.dumps({"isDraft": True, "body": self.body, "assets": self.assets}) if self.draft else None
        if "--notes-file" in args:
            self.body = Path(args[args.index("--notes-file") + 1]).read_text()
        if command == "create":
            assert "--draft" in args and "--verify-tag" in args
            self.draft = True
        if command == "upload":
            assert self.draft and not self.public
            if self.failure == "upload":
                raise RuntimeError("Injected upload failure before any asset was accepted")
            for file in (Path(a) for a in args[3:] if a != "--clobber"):
                self.accept(file)
                if self.failure == "partial-upload" and file.name.endswith(".dmg"):
                    raise RuntimeError("Injected upload failure after the DMG was accepted")
        if command == "download":
            if self.failure == "download":
                raise RuntimeError("Injected verification download failure")
            directory = Path(args[args.index("--dir") + 1])
            directory.mkdir()
            names = sorted(asset["name"] for asset in self.assets if asset["name"] in self.files)
            for name in names:
                shutil.copyfile(self.files[name], directory / name)
            if self.failure == "corrupt":
                (directory / names[0]).write_text("corrupted")
            if self.failure == "missing":
                (directory / names[0]).unlink()
        if command == "edit" and "--draft=false" in args:
            assert self.draft and self.files
            self.public = True
            self.draft = False
        return ""


class ReleaseTests(unittest.TestCase):
    def setUp(self):
        scratch_parent = os.environ.get("TMPDIR") or (tempfile.gettempdir() if os.name == "nt" else "/var/tmp")
        self.temp = tempfile.TemporaryDirectory(prefix="mm-release-test-", dir=scratch_parent)
        self.addCleanup(self.temp.cleanup)
        # Production runs on Linux; make its nested verification scratch portable in tests.
        self.old_tmpdir = os.environ.get("TMPDIR")
        os.environ["TMPDIR"] = self.temp.name
        self.addCleanup(self.restore_tmpdir)
        self.root = Path(self.temp.name)
        self.artifacts = self.root / "artifacts"
        self.artifacts.mkdir()
        for name in release.expected_assets("3.1.1", False, True):
            (self.artifacts / name).write_text(name)
        self.upload = self.root / "upload"
        release.prepare(self.artifacts, self.upload, "3.1.1", False, True)
        self.needs = {job: {"result": "success", "outputs": {}}
                      for job in (*release.BUILD_JOBS, "release_metadata", "checksums")}
        self.needs["release_metadata"]["outputs"]["game_version"] = "3.1.1"
        self.needs["build-macos"]["outputs"]["signed"] = "false"

    def restore_tmpdir(self):
        if self.old_tmpdir is None:
            os.environ.pop("TMPDIR", None)
        else:
            os.environ["TMPDIR"] = self.old_tmpdir

    def test_failed_matrix_or_checksum_never_contacts_github(self):
        for job in self.needs:
            for result in ("failure", "cancelled", "skipped"):
                with self.subTest(job=job, result=result):
                    needs = copy.deepcopy(self.needs)
                    needs[job]["result"] = result
                    github = FakeGitHub()
                    with self.assertRaises(RuntimeError):
                        release.publish(self.upload, "v3.1.1", needs, github)
                    self.assertEqual(github.calls, [])
                    self.assertFalse(github.public)

    def test_upload_and_verification_failures_remain_private(self):
        for failure in ("upload", "partial-upload", "download", "corrupt", "missing"):
            with self.subTest(failure=failure):
                github = FakeGitHub(failure)
                with self.assertRaises(RuntimeError):
                    release.publish(self.upload, "v3.1.1", self.needs, github)
                self.assertTrue(github.draft)
                self.assertFalse(github.public)

    def test_complete_release_publishes_last_and_can_resume_draft(self):
        for existing in (False, True):
            github = FakeGitHub(existing=existing)
            release.publish(self.upload, "v3.1.1", self.needs, github)
            self.assertTrue(github.public)
            self.assertEqual(github.calls[-1], ("release", "edit", "v3.1.1", "--draft=false", "--verify-tag"))

    def test_missing_artifact_and_invalid_checksum(self):
        next(self.artifacts.iterdir()).unlink()
        with self.assertRaises(RuntimeError):
            release.prepare(self.artifacts, self.root / "incomplete", "3.1.1", False, True)
        (self.upload / "SHA256SUMS.txt").write_text("wrong")
        github = FakeGitHub()
        with self.assertRaises(RuntimeError):
            release.publish(self.upload, "v3.1.1", self.needs, github)
        self.assertEqual(github.calls, [])

    def test_obsolete_draft_asset_rejected_before_mutation_and_retryable(self):
        github = FakeGitHub(existing=True)
        valid_asset = next(self.upload.iterdir()).name
        github.assets = [{"name": valid_asset}, {"name": "obsolete-build.zip"}]
        with self.assertRaisesRegex(RuntimeError, "Remove these assets from the draft and retry"):
            release.publish(self.upload, "v3.1.1", self.needs, github)
        self.assertEqual([call[1] for call in github.calls], ["view"])
        self.assertTrue(github.draft)
        self.assertFalse(github.public)
        github.assets.pop()
        release.publish(self.upload, "v3.1.1", self.needs, github)
        self.assertTrue(github.public)

    def test_workflow_gate_covers_every_build(self):
        workflow = release_workflow_text()
        self.assertNotIn("types: [published]", workflow)
        publication = workflow.split("  publish-release:\n", 1)[1]
        needs = publication.split("    needs:\n", 1)[1].split("    if:", 1)[0]
        self.assertEqual({line.strip()[2:] for line in needs.splitlines()}, set(self.needs))
        self.assertIn("success() && github.event_name == 'push' && github.ref_type == 'tag'", publication)
        self.assertIn("RELEASE_NEEDS: ${{ toJSON(needs) }}", publication)
        self.assertIn("run: python3 packaging/Release.py publish", publication)
        self.assertNotIn("contents: write", workflow.split("  publish-release:", 1)[0])

    def test_android_release_apk_verifies_dual_abi(self):
        self.assertIn("MightyMike-3.1.1-android.apk", release.expected_assets("3.1.1", False, True))
        self.assertIn("MightyMike-3.1.1-android-unsigned.apk", release.expected_assets("3.1.1", False, False))

        workflow = release_workflow_text()
        android_section = workflow.split("  build-android:\n", 1)[1].split("  build-ios:\n", 1)[0]
        self.assertIn("ABIS: arm64-v8a x86_64", android_section)
        self.assertIn('"lib/arm64-v8a/libmain.so"', android_section)
        self.assertIn('"lib/x86_64/libmain.so"', android_section)

    def test_apple_mobile_release_uploads_dsym_archives(self):
        expected = release.expected_assets("3.1.1", False, True)
        self.assertIn("MightyMike-3.1.1-ios-dSYM.zip", expected)
        self.assertIn("MightyMike-3.1.1-tvos-dSYM.zip", expected)

        workflow = release_workflow_text()
        ios_section = workflow.split("  build-ios:\n", 1)[1].split("  build-tvos:\n", 1)[0]
        tvos_section = workflow.split("  build-tvos:\n", 1)[1].split("  build-linux-deb:\n", 1)[0]
        self.assertIn("MightyMike-${{ env.GAME_VERSION }}-ios-dSYM.zip", ios_section)
        self.assertIn("MightyMike-${{ env.GAME_VERSION }}-tvos-dSYM.zip", tvos_section)

    def test_signing_disclosure_changes_on_draft_retry(self):
        uploads = {}
        for signed in (False, True):
            artifacts = self.root / f"signing-artifacts-{signed}"
            artifacts.mkdir()
            for name in release.expected_assets("3.1.1", signed, True):
                (artifacts / name).write_text(name)
            uploads[signed] = self.root / f"signing-upload-{signed}"
            release.prepare(artifacts, uploads[signed], "3.1.1", signed, True)
        for previous, current in ((False, True), (True, False)):
            # An upload that failed before accepting anything leaves nothing to clean up.
            github = FakeGitHub(failure="upload", existing=True)
            needs = copy.deepcopy(self.needs)
            needs["build-macos"]["outputs"]["signed"] = str(previous).lower()
            with self.assertRaises(RuntimeError):
                release.publish(uploads[previous], "v3.1.1", needs, github)
            self.assertEqual(github.assets, [])
            github.failure = None
            needs["build-macos"]["outputs"]["signed"] = str(current).lower()
            release.publish(uploads[current], "v3.1.1", needs, github)
            self.assertEqual(github.body, release.signing_notice(current) + "Existing notes")
            self.assertTrue(github.public)

            # An upload that failed after the DMG was accepted leaves the old signing's DMG
            # on the draft: a retry with the other signing is refused before any change...
            github = FakeGitHub(failure="partial-upload", existing=True)
            needs["build-macos"]["outputs"]["signed"] = str(previous).lower()
            with self.assertRaises(RuntimeError):
                release.publish(uploads[previous], "v3.1.1", needs, github)
            stale_dmg = next(name for name in github.files if name.endswith(".dmg"))
            github.failure = None
            needs["build-macos"]["outputs"]["signed"] = str(current).lower()
            calls_before_retry = len(github.calls)
            with self.assertRaisesRegex(RuntimeError, "Remove these assets from the draft and retry"):
                release.publish(uploads[current], "v3.1.1", needs, github)
            self.assertEqual([call[1] for call in github.calls[calls_before_retry:]], ["view"])
            self.assertTrue(github.draft)
            self.assertFalse(github.public)
            # ...and succeeds once that DMG is removed from the draft.
            github.remove_asset(stale_dmg)
            release.publish(uploads[current], "v3.1.1", needs, github)
            self.assertEqual(github.body, release.signing_notice(current) + "Existing notes")
            self.assertTrue(github.public)


unittest.main()
