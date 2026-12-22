import json
import unittest

from support import player, run_once, state


class CliTest(unittest.TestCase):
    def test_once_prints_current_state_json(self):
        with run_once(
            state(
                player(
                    "mock.player",
                    status="Paused",
                    title="Paused Track",
                    artist="Artist",
                    album="Album",
                    length=90_000_000,
                    position=10_500_000,
                )
            )
        ) as (proc, parsed, _):
            self.assertEqual(proc.returncode, 0, proc.stderr)
            self.assertIsInstance(parsed, dict)
            self.assertEqual(parsed["status"], "Paused")
            self.assertEqual(parsed["title"], "Paused Track")
            self.assertEqual(parsed["duration"], 90.0)
            self.assertEqual(parsed["position"], 10.5)
            self.assertEqual(parsed["player"], "mock.player")

    def test_once_without_players_is_empty_stopped_state(self):
        with run_once(state()) as (proc, parsed, _):
            self.assertEqual(proc.returncode, 0, proc.stderr)
            self.assertEqual(parsed["status"], "Stopped")
            self.assertEqual(parsed["title"], "")
            self.assertIsNone(parsed["art"])
            self.assertEqual(parsed["player"], "")


if __name__ == "__main__":
    unittest.main()
