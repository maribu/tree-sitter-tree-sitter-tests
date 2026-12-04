from unittest import TestCase

from tree_sitter import Language, Parser
import tree_sitter_tree_sitter_tests


class TestLanguage(TestCase):
    def test_can_load_grammar(self):
        try:
            Parser(Language(tree_sitter_tree_sitter_tests.language()))
        except Exception:
            self.fail("Error loading tree-sitter grammar for tree-sitter corpus tests grammar")
