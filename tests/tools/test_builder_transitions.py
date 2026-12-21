"""Every node builder has to carry the transition surface a port can set.

A port that writes `transitionEasing = 4` on a builder that silently drops it looks correct and
behaves wrong: `svg()` was missing the parameter, so three custom cubic-beziers in tooltips-1 fell
back to the default curve and the tooltip faded in early. This checks the source so a new builder
cannot repeat that.
"""

import os
import re
import unittest

FRAMEWORK = os.path.join(os.path.dirname(__file__), "..", "..", "kui", "ui.kes")

BUILDERS = ["column", "row", "box", "text", "button", "input", "image", "scroll", "svg"]
REQUIRED = ["transitionMs", "transitionEasing"]


def function_source(name, source):
    start = source.find("public function %s(" % name)
    if start < 0:
        return ""
    end = source.find("\npublic function ", start + 1)
    return source[start:end if end > 0 else len(source)]


class BuilderTransitions(unittest.TestCase):
    def setUp(self):
        with open(FRAMEWORK, encoding="utf-8") as handle:
            self.source = handle.read()

    def test_every_builder_declares_the_transition_surface(self):
        for name in BUILDERS:
            body = function_source(name, self.source)
            self.assertTrue(body, "%s not found" % name)
            signature = body[: body.find(") : Node =")]
            for parameter in REQUIRED:
                self.assertIn(parameter, signature,
                              "%s() does not declare %s()" % (name, parameter))

    def test_every_builder_forwards_the_easing(self):
        for name in BUILDERS:
            body = function_source(name, self.source)
            self.assertIn("transitionEasing = transitionEasing", body,
                          "%s() declares a transition easing but never forwards it" % name)

    def test_every_builder_forwards_every_parameter(self):
        """A parameter that a builder takes and drops looks set and does nothing."""
        for name in BUILDERS:
            body = function_source(name, self.source)
            signature, _, built = body.partition(") : Node =")
            built = built.split("\n\n", 1)[0]
            # What is passed, rather than the name of the field it is passed to.
            passed = re.sub(r"\b\w+ = ", "", built)
            for parameter in re.findall(r"(\w+) : ", signature):
                self.assertRegex(passed, r"\b%s\b" % parameter,
                                 "%s() takes %s and never uses it" % (name, parameter))


if __name__ == "__main__":
    unittest.main()
