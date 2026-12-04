package tree_sitter_tree_sitter_tests_test

import (
	"testing"

	tree_sitter "github.com/tree-sitter/go-tree-sitter"
	tree_sitter_tree_sitter_tests "github.com/maribu/tree-sitter-tree-sitter-tests/bindings/go"
)

func TestCanLoadGrammar(t *testing.T) {
	language := tree_sitter.NewLanguage(tree_sitter_tree_sitter_tests.Language())
	if language == nil {
		t.Errorf("Error loading tree-sitter grammar for tree-sitter corpus tests grammar")
	}
}
