"""AI agents use an app: the copy that answers them has no window and passes each call to the app that runs.

The app is tests/kui/agentapp.kes. It runs headless here, and the copy starts it on the first call.
"""
import base64
import json
import os
import subprocess
import tempfile
import threading
import time
import unittest
import uuid
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
BINARY = Path(os.environ.get("KUI_BUILD_DIR", ROOT / "build")) / "test-agents"
PNG = b"\x89PNG"


class Agent:
    """The part of an MCP client that a tool call needs."""

    def __init__(self, env):
        self.process = subprocess.Popen([BINARY, "--mcp"], env=env, stdin=subprocess.PIPE, stdout=subprocess.PIPE,
                                        text=True, encoding="utf-8")
        self.sent = 0
        self.server = self.ask("initialize", protocolVersion="2025-06-18", capabilities={},
                               clientInfo={"name": "test", "version": "1"})["result"]
        self.write({"jsonrpc": "2.0", "method": "notifications/initialized"})

    def write(self, message):
        self.process.stdin.write(json.dumps(message, ensure_ascii=False) + "\n")
        self.process.stdin.flush()

    def ask(self, method, **params):
        self.sent += 1
        self.write({"jsonrpc": "2.0", "id": self.sent, "method": method, "params": params})
        answer = json.loads(self.process.stdout.readline())
        assert answer["id"] == self.sent, answer
        return answer

    def call(self, tool, /, **arguments):
        return self.ask("tools/call", name=tool, arguments=arguments)["result"]

    def text(self, tool, /, **arguments):
        answer = self.call(tool, **arguments)
        assert not answer.get("isError"), answer
        return answer["content"][0]["text"]

    def problem(self, tool, /, **arguments):
        answer = self.call(tool, **arguments)
        assert answer.get("isError"), answer
        return answer["content"][0]["text"]

    def close(self):
        self.process.stdin.close()
        code = self.process.wait(10)
        self.process.stdout.close()
        return code


class Agents(unittest.TestCase):
    def setUp(self):
        self.temp = tempfile.TemporaryDirectory()
        self.started = Path(self.temp.name) / "started"
        # A development build is known by its title, so each test has an app of its own.
        self.title = f"Agent notes {uuid.uuid4().hex[:8]}"
        self.env = dict(os.environ, KUI_HEADLESS="1", KUI_SOFTWARE="1", KUI_FRAMES="1000000000",
                        KUI_TEST_TITLE=self.title, KUI_TEST_STARTED=str(self.started))
        self.agents = []

    def tearDown(self):
        for agent in self.agents:
            agent.close()
        if self.started.exists():
            self.run_app("--call", "quit")
        self.temp.cleanup()

    def agent(self):
        self.agents.append(Agent(self.env))
        return self.agents[-1]

    def run_app(self, *words):
        return subprocess.run([BINARY, *words], env=self.env, capture_output=True, text=True, encoding="utf-8", timeout=60)

    def test_the_tools_are_listed_without_the_app(self):
        agent = self.agent()
        self.assertEqual(agent.server["serverInfo"]["name"], self.title)
        self.assertEqual(agent.server["instructions"], "A list of notes.")
        tools = {tool["name"]: tool for tool in agent.ask("tools/list")["result"]["tools"]}
        self.assertEqual(list(tools)[:3], ["add_note", "list_notes", "count"])
        self.assertIn("screen_click", tools)
        note = tools["add_note"]["inputSchema"]
        self.assertEqual(note["required"], ["text"])
        self.assertEqual(note["properties"]["text"]["description"], "The words of the note.")
        self.assertTrue(tools["list_notes"]["annotations"]["readOnlyHint"])
        self.assertFalse(tools["add_note"]["annotations"]["readOnlyHint"])
        self.assertEqual(set(tools["count"]["outputSchema"]["properties"]), {"notes", "words"})
        self.assertFalse(self.started.exists(), "Listing the tools started the app")

    def test_tools_change_the_app_that_runs(self):
        agent = self.agent()
        self.assertEqual(agent.text("add_note", text="Anrufen: Zoë 🎉"), "Done.")
        self.assertEqual(json.loads(agent.text("list_notes")), ["Buy milk", "Anrufen: Zoë 🎉"])
        self.assertEqual(agent.call("count")["structuredContent"], {"notes": 2, "words": 5})
        self.assertEqual(agent.text("remove_note", text="Buy milk"), "Removed Buy milk")
        # An Error of the tool reaches the agent, and the app goes on.
        self.assertEqual(agent.problem("remove_note", text="Buy milk"), 'There is no note "Buy milk"')
        self.assertIn('no field "words"', agent.problem("add_note", words="a"))
        picture = agent.call("dot")["content"][0]
        self.assertEqual((picture["type"], picture["mimeType"]), ("image", "image/png"))
        self.assertEqual(base64.b64decode(picture["data"]), PNG)
        long = "word " * 200_000
        agent.text("add_note", text=long)
        self.assertEqual(json.loads(agent.text("list_notes"))[-1], long)
        # Another agent finds the same app.
        self.assertEqual(self.agent().call("count")["structuredContent"]["notes"], 2)

    def test_a_call_is_not_someone_going_back(self):
        agent = self.agent()
        agent.text("add_note", text="Call Ana")
        self.assertEqual(agent.text("times_back"), "0")
        self.assertEqual(agent.text("times_back"), "0")

    def test_agents_that_ask_at_once_each_get_their_own_answer(self):
        agents = [self.agent() for _ in range(6)]
        agents[0].text("count")
        wrong = []

        def work(agent, name):
            for i in range(15):
                agent.text("add_note", text=f"{name}-{i}")
                if agent.text("remove_note", text=f"{name}-{i}") != f"Removed {name}-{i}":
                    wrong.append((name, i))

        threads = [threading.Thread(target=work, args=(agent, f"a{n}")) for n, agent in enumerate(agents)]
        for thread in threads:
            thread.start()
        for thread in threads:
            thread.join(60)
        self.assertEqual(wrong, [])
        self.assertEqual(json.loads(agents[0].text("list_notes")), ["Buy milk"])

    def test_an_agent_uses_the_window(self):
        agent = self.agent()
        shown = agent.text("screen_read")
        self.assertIn('textbox "New note" [draft]', shown)
        self.assertIn('button "Add" (disabled)', shown)
        self.assertIn('  text "Buy milk"', shown)
        self.assertIn("Commands: Clear all (Removes every note)", shown)
        self.assertNotIn("hunter2", shown)
        shown = agent.text("screen_type", name="New note", text="Résumé")
        self.assertIn('textbox "New note" = "Résumé" [draft] (focused)', shown)
        self.assertIn('  text "Résumé"', agent.text("screen_click", name="Add"))
        self.assertIn('checkbox "Quiet" (focused, selected)', agent.text("screen_click", name="Quiet"))
        # The answer waits for the dialog to open, and for the event that closes it.
        self.assertIn('button "Yes"', agent.text("screen_click", name="remove"))
        self.assertNotIn('button "Yes"', agent.text("screen_press", key="escape"))
        self.assertNotIn("Buy milk", agent.text("screen_command", name="Clear all"))
        picture = agent.call("screen_picture")["content"][0]
        self.assertTrue(base64.b64decode(picture["data"]).startswith(PNG))

        self.assertIn('Nothing on screen is called "Send"', agent.problem("screen_click", name="Send"))
        self.assertEqual(agent.problem("screen_click", name="Add"), '"Add" is disabled')
        self.assertIn('no command "Clear"', agent.problem("screen_command", name="Clear"))
        self.assertIn('no key "Bogus"', agent.problem("screen_press", key="Bogus"))

    def test_a_script_calls_a_tool(self):
        listed = self.run_app("--tools")
        self.assertEqual(listed.returncode, 0)
        self.assertIn("add_note: Adds a note to the list.", listed.stdout)
        self.assertFalse(self.started.exists())
        self.assertEqual(self.run_app("--call", "add_note", '{"text": "Call Ana"}').stdout, "Done.\n")
        self.assertEqual(json.loads(self.run_app("--call", "list_notes").stdout), ["Buy milk", "Call Ana"])
        path = Path(self.run_app("--call", "dot").stdout.strip())
        self.assertEqual(path.read_bytes(), PNG)
        for words, problem in ((("--call",), "tool's name"), (("--call", "fly"), "no tool fly"),
                               (("--call", "add_note", "{"), "JSON")):
            failed = self.run_app(*words)
            self.assertNotEqual(failed.returncode, 0)
            self.assertIn(problem, failed.stderr)

    def test_a_call_starts_an_app_that_ended_and_a_signal_ends_one(self):
        agent = self.agent()
        app = subprocess.Popen([BINARY], env=self.env)
        while not self.started.exists():
            time.sleep(0.02)
        agent.text("add_note", text="b")
        app.terminate()
        app.wait(10)
        # The app that the next call starts begins with its first note.
        self.assertEqual(json.loads(agent.text("list_notes")), ["Buy milk"])


if __name__ == "__main__":
    unittest.main()
