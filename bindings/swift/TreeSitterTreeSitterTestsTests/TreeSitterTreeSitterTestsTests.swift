import XCTest
import SwiftTreeSitter
import TreeSitterTreeSitterTests

final class TreeSitterTreeSitterTestsTests: XCTestCase {
    func testCanLoadGrammar() throws {
        let parser = Parser()
        let language = Language(language: tree_sitter_tree_sitter_tests())
        XCTAssertNoThrow(try parser.setLanguage(language),
                         "Error loading tree-sitter grammar for tree-sitter corpus tests grammar")
    }
}
