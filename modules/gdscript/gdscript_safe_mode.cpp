/**************************************************************************/
/*  gdscript_safe_mode.cpp                                                */
/**************************************************************************/
/*                         This file is part of:                          */
/*                             GODOT ENGINE                               */
/*                        https://godotengine.org                         */
/**************************************************************************/
/* Copyright (c) 2014-present Godot Engine contributors (see AUTHORS.md). */
/* Copyright (c) 2007-2014 Juan Linietsky, Ariel Manzur.                  */
/*                                                                        */
/* Permission is hereby granted, free of charge, to any person obtaining  */
/* a copy of this software and associated documentation files (the        */
/* "Software"), to deal in the Software without restriction, including    */
/* without limitation the rights to use, copy, modify, merge, publish,    */
/* distribute, sublicense, and/or sell copies of the Software, and to     */
/* permit persons to whom the Software is furnished to do so, subject to  */
/* the following conditions:                                              */
/*                                                                        */
/* The above copyright notice and this permission notice shall be         */
/* included in all copies or substantial portions of the Software.        */
/*                                                                        */
/* THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND,        */
/* EXPRESS OR IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF     */
/* MERCHANTABILITY, FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. */
/* IN NO EVENT SHALL THE AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY   */
/* CLAIM, DAMAGES OR OTHER LIABILITY, WHETHER IN AN ACTION OF CONTRACT,   */
/* TORT OR OTHERWISE, ARISING FROM, OUT OF OR IN CONNECTION WITH THE      */
/* SOFTWARE OR THE USE OR OTHER DEALINGS IN THE SOFTWARE.                 */
/**************************************************************************/

#include "gdscript_safe_mode.h"

#include "gdscript.h"
#include "gdscript_function.h"
#include "gdscript_parser.h"
#include "gdscript_safe_grants.h"
#include "gdscript_safe_guard.h"
#include "gdscript_utility_functions.h"

#include "core/config/engine.h"
#include "core/config/project_settings.h"
#include "core/core_constants.h"
#include "core/object/class_db.h"
#include "core/object/script_language.h"
#include "core/os/os.h"

/**** Allow lists, shared by both layers ****/

static bool _is_log_utility(const StringName &p_name) {
	return p_name == SNAME("print") || p_name == SNAME("print_rich") || p_name == SNAME("printerr") || p_name == SNAME("printt") ||
			p_name == SNAME("prints") || p_name == SNAME("printraw") || p_name == SNAME("print_verbose") || p_name == SNAME("push_error") ||
			p_name == SNAME("push_warning");
}

bool GDScriptSafeMode::is_log_utility(const StringName &p_name) {
	return _is_log_utility(p_name);
}

// Methods of a plain value whose size the memory caps look at (`GDScriptSafeGuard::estimate_call()`): never proven while
// compiling, never let through by a guard's flag.
bool GDScriptSafeMode::is_sized_value_method(const StringName &p_name) {
	static const char *const sized[] = { "repeat", "rpad", "lpad", "replace", "replacen", "join", "resize", "append", "push_back", "push_front", "insert", "append_array", "merge", "duplicate", "duplicate_deep", "pad_zeros", "pad_decimals", "indent", "format", "decompress", "decompress_dynamic" };
	for (const char *name : sized) {
		if (p_name == name) {
			return true;
		}
	}
	return false;
}

static bool _is_allowed_utility(const StringName &p_name) {
	if (Variant::has_utility_function(p_name)) {
		if (Variant::get_utility_function_type(p_name) == Variant::UTILITY_FUNC_TYPE_MATH) {
			return true;
		}
		static const char *allowed[] = { "typeof", "type_string", "str", "error_string", "print", "print_rich", "printerr",
			"printt", "prints", "printraw", "print_verbose", "push_error", "push_warning", "hash", "is_same",
			"is_instance_valid", "randi", "randf", "randi_range", "randf_range", "randfn", "rand_from_seed", "nearest_po2" };
		for (const char *E : allowed) {
			if (p_name == E) {
				return true;
			}
		}
		return false;
	}
	return GDScriptSafeMode::is_allowed_gdscript_utility(p_name);
}

bool GDScriptSafeMode::is_allowed_gdscript_utility(const StringName &p_name) {
	static const char *allowed_gdscript[] = { "convert", "char", "ord", "range", "Color8", "len", "is_instance_of" };
	for (const char *E : allowed_gdscript) {
		if (p_name == E) {
			return true;
		}
	}
	return false;
}

bool GDScriptSafeMode::is_allowed_utility(const StringName &p_name) {
	return _is_allowed_utility(p_name);
}

// Methods of plain values that reach outside the script. Callable and Signal are handled apart.
static bool _is_denied_value_method(const StringName &p_name) {
	// The PackedByteArray ones can build any object from bytes.
	return p_name == "decode_var" || p_name == "decode_var_size" || p_name == "has_encoded_var" || p_name == "encode_var";
}

bool GDScriptSafeMode::is_denied_value_method(const StringName &p_name) {
	return _is_denied_value_method(p_name);
}

// Only called directly: a method taken as a value would be a way round the checks on its arguments.
bool GDScriptSafeMode::is_allowed_callable_method(const StringName &p_name) {
	static const char *allowed[] = { "call", "callv", "bind", "bindv", "unbind", "is_valid", "is_null", "is_custom", "is_standard",
		"hash", "get_method", "get_object", "get_object_id", "get_argument_count", "get_bound_arguments",
		"get_bound_arguments_count", "get_unbound_arguments_count" };
	for (const char *E : allowed) {
		if (p_name == E) {
			return true;
		}
	}
	return false;
}

// The methods of a Signal that need no look at its object or at the arguments.
bool GDScriptSafeMode::is_plain_signal_method(const StringName &p_name) {
	return p_name == "disconnect" || p_name == "is_connected" || p_name == "is_null" || p_name == "get_name" ||
			p_name == "get_object" || p_name == "get_object_id" || p_name == "has_connections";
}

bool GDScriptSafeMode::is_allowed_own_signal_method(const StringName &p_name, int p_argument_count) {
	// As `_allows()` answers for a Signal: `connect` with flags is looked at when it runs.
	return is_plain_signal_method(p_name) || p_name == "emit" || p_name == "get_connections" || (p_name == "connect" && p_argument_count < 2);
}

static bool _is_allowed_builtin_type_name(const StringName &p_name) {
	return p_name == "Variant" || p_name == "Nil" || Variant::get_type_by_name(p_name) < Variant::VARIANT_MAX;
}

// A name that means something outside the script.
static bool _is_world_name(const StringName &p_name) {
	if (p_name == "RefCounted" || _is_allowed_builtin_type_name(p_name)) {
		return false;
	}
	return ClassDB::class_exists(p_name) || Engine::get_singleton()->has_singleton(p_name) ||
			ScriptServer::is_global_class(p_name) || ProjectSettings::get_singleton()->has_autoload(p_name) ||
			GDScriptLanguage::get_singleton()->get_named_globals_map().has(p_name);
}

static HashMap<StringName, GDScriptSafeMode::NativeClass> &_native_classes() {
	static HashMap<StringName, GDScriptSafeMode::NativeClass> classes;
	return classes;
}

void GDScriptSafeMode::register_native_class(const StringName &p_name, const NativeClass &p_class) {
	_native_classes()[p_name] = p_class;
}

void GDScriptSafeMode::unregister_native_classes() {
	_native_classes().clear();
}

const GDScriptSafeMode::NativeClass *GDScriptSafeMode::find_native_class(const StringName &p_name) {
	HashMap<StringName, NativeClass>::Iterator E = _native_classes().find(p_name);
	return E ? &E->value : nullptr;
}

/**** Layer 1: the syntax tree ****/

namespace {

struct SyntaxCheck {
	using Parser = GDScriptParser;

	List<Pair<int, String>> &errors;
	HashSet<StringName> declared;
	HashSet<StringName> functions;
	HashSet<StringName> classes;
	bool collecting = true;
	int depth = 0;
	int deepest = 0; // Since the last reset.
	int64_t initializer_depths = 0;
	int class_count = 0;
	bool too_deep = false;

	SyntaxCheck(List<Pair<int, String>> &p_errors) :
			errors(p_errors) {}

	void refuse(const Parser::Node *p_node, const String &p_what) {
		if (!collecting) {
			errors.push_back(Pair<int, String>(p_node->start_line, "Safe mode: " + p_what));
		}
	}

	void declare(const Parser::IdentifierNode *p_id) {
		if (p_id == nullptr) {
			return;
		}
		if (collecting) {
			declared.insert(p_id->name);
			return;
		}
		// Declaring the name of a refused utility would make it look like the script's own.
		const bool utility = GDScriptUtilityFunctions::function_exists(p_id->name) || Variant::has_utility_function(p_id->name);
		if (_is_world_name(p_id->name) || _is_denied_value_method(p_id->name) || (utility && !_is_allowed_utility(p_id->name))) {
			refuse(p_id, vformat(R"(the name "%s" belongs to the engine.)", p_id->name));
		}
	}

	void use(const Parser::IdentifierNode *p_id) {
		if (collecting || p_id == nullptr) {
			return;
		}
		const StringName &name = p_id->name;
		if (name == "RID") {
			// An object turned into a RID runs its `get_rid`, unchecked, and a RID is of no use to a safe script.
			refuse(p_id, R"("RID" is not available.)");
			return;
		}
		if (!_is_world_name(name)) {
			// `Object` is a type a variable may have (see `type()`), not a value: `Object.new()`.
			if (declared.has(name) || (_is_allowed_builtin_type_name(name) && name != "Object") ||
					CoreConstants::is_global_constant(name) || CoreConstants::is_global_enum(name) ||
					name == "PI" || name == "TAU" || name == "INF" || name == "NAN" ||
					ClassDB::has_integer_constant("RefCounted", name)) { // `CONNECT_ONE_SHOT` and its like.
				return;
			}
		}
		refuse(p_id, vformat(R"("%s" is not available.)", name));
	}

	void annotations(const Parser::Node *p_node) {
		for (const Parser::AnnotationNode *A : p_node->annotations) {
			annotation(A);
		}
	}

	void annotation(const Parser::AnnotationNode *p_annotation) {
		const String name = p_annotation->name;
		if (!name.begins_with("@export") && !name.begins_with("@warning_ignore") && name != "@abstract") {
			refuse(p_annotation, vformat(R"(the annotation "%s" is not available.)", name));
		}
		for (const Parser::ExpressionNode *E : p_annotation->arguments) {
			node(E);
		}
	}

	void type(const Parser::TypeNode *p_type) {
		if (p_type == nullptr) {
			return;
		}
		if (!collecting && !p_type->type_chain.is_empty()) {
			const StringName &name = p_type->type_chain[0]->name;
			// `Object` is fine as the type of a variable; its statics and constructor are not reachable from here.
			if (name != "Object" && name != "RefCounted" && name != "void" && !GDScriptSafeMode::find_native_class(name)) {
				use(p_type->type_chain[0]);
			}
		}
		for (const Parser::TypeNode *T : p_type->container_types) {
			type(T);
		}
	}

	void assignable(const Parser::AssignableNode *p_node) {
		declare(p_node->identifier);
		type(p_node->datatype_specifier);
		node(p_node->initializer);
	}

	void function(const Parser::FunctionNode *p_function) {
		declare(p_function->identifier);
		for (const Parser::ParameterNode *P : p_function->parameters) {
			assignable(P);
		}
		if (p_function->rest_parameter) {
			assignable(p_function->rest_parameter);
		}
		type(p_function->return_type);
		node(p_function->body);
	}

	void add_initializer_depth(const Parser::Node *p_node) {
		if (collecting) {
			return;
		}
		const int64_t before = initializer_depths;
		initializer_depths += deepest - depth;
		if (before <= GDScriptSafeMode::MAX_INITIALIZER_DEPTHS && initializer_depths > GDScriptSafeMode::MAX_INITIALIZER_DEPTHS) {
			refuse(p_node, "the constants and variables of this script are too many or nested too deeply.");
		}
	}

	void initializer(const Parser::ExpressionNode *p_value) {
		if (p_value == nullptr) {
			return;
		}
		deepest = depth;
		node(p_value);
		add_initializer_depth(p_value);
	}

	void class_node(const Parser::ClassNode *p_class, bool p_root) {
		if (!collecting && !p_root && ++class_count == GDScriptSafeMode::MAX_CLASSES + 1) {
			refuse(p_class, "too many inner classes.");
		}
		annotations(p_class);
		if (p_root) {
			if (p_class->identifier) {
				refuse(p_class, "\"class_name\" is not available.");
			}
		} else {
			declare(p_class->identifier);
		}
		if (collecting && p_class->identifier) {
			classes.insert(p_class->identifier->name);
		}
		if (collecting && !p_class->extends.is_empty()) {
			// What the engine class gives the script is named as if it were its own; the VM checks each use.
			const GDScriptSafeMode::NativeClass *native = GDScriptSafeMode::find_native_class(p_class->extends[0]->name);
			if (native && native->extendable) {
				for (const StringName &E : native->properties) {
					declared.insert(E);
				}
				for (const StringName &E : native->methods) {
					declared.insert(E);
					functions.insert(E);
				}
			}
		}
		if (!p_class->extends_path.is_empty()) {
			refuse(p_class, "a script cannot extend a file.");
		} else if (!collecting && !p_class->extends.is_empty()) {
			const StringName &base = p_class->extends[0]->name;
			const GDScriptSafeMode::NativeClass *native = GDScriptSafeMode::find_native_class(base);
			if (base != "RefCounted" && (p_root || !classes.has(base)) && !(native && native->extendable)) {
				refuse(p_class, vformat(R"(a script cannot extend "%s".)", base));
			}
		}

		for (const Parser::ClassNode::Member &member : p_class->members) {
			switch (member.type) {
				case Parser::ClassNode::Member::CLASS:
					class_node(member.m_class, false);
					break;
				case Parser::ClassNode::Member::CONSTANT:
					annotations(member.constant);
					declare(member.constant->identifier);
					type(member.constant->datatype_specifier);
					initializer(member.constant->initializer);
					break;
				case Parser::ClassNode::Member::VARIABLE:
					deepest = depth;
					variable(member.variable);
					add_initializer_depth(member.variable);
					break;
				case Parser::ClassNode::Member::FUNCTION:
					annotations(member.function);
					if (collecting && member.function->identifier) {
						functions.insert(member.function->identifier->name);
					}
					function(member.function);
					break;
				case Parser::ClassNode::Member::SIGNAL:
					annotations(member.signal);
					declare(member.signal->identifier);
					for (const Parser::ParameterNode *P : member.signal->parameters) {
						assignable(P);
					}
					break;
				case Parser::ClassNode::Member::ENUM:
					annotations(member.m_enum);
					declare(member.m_enum->identifier);
					for (const Parser::EnumNode::Value &V : member.m_enum->values) {
						declare(V.identifier);
						initializer(V.custom_value);
					}
					break;
				case Parser::ClassNode::Member::ENUM_VALUE:
					declare(member.enum_value.identifier);
					initializer(member.enum_value.custom_value);
					break;
				case Parser::ClassNode::Member::GROUP:
					annotation(member.annotation);
					break;
				case Parser::ClassNode::Member::UNDEFINED:
					refuse(p_class, "unknown member.");
					break;
			}
		}
	}

	void variable(const Parser::VariableNode *p_variable) {
		annotations(p_variable);
		assignable(p_variable);
		switch (p_variable->property) {
			case Parser::VariableNode::PROP_NONE:
				break;
			case Parser::VariableNode::PROP_INLINE:
				declare(p_variable->setter_parameter);
				if (p_variable->setter) {
					function(p_variable->setter);
				}
				if (p_variable->getter) {
					function(p_variable->getter);
				}
				break;
			case Parser::VariableNode::PROP_SETGET:
				use(p_variable->setter_pointer);
				use(p_variable->getter_pointer);
				break;
		}
	}

	void call(const Parser::CallNode *p_call) {
		for (const Parser::ExpressionNode *E : p_call->arguments) {
			node(E);
		}
		if (p_call->is_super) {
			return; // Only the script's own base chain: checked when it runs.
		}
		if (p_call->callee == nullptr) {
			refuse(p_call, "unknown call.");
			return;
		}
		if (p_call->callee->type != Parser::Node::IDENTIFIER) {
			node(p_call->callee);
			return;
		}
		if (collecting) {
			return;
		}
		// A bare call is a function of this script, an allowed utility or a value's constructor. Never a variable:
		// `load(...)` is the utility even where a variable is called `load`.
		const StringName &name = static_cast<const Parser::IdentifierNode *>(p_call->callee)->name;
		if (functions.has(name) || _is_allowed_utility(name)) {
			return;
		}
		if (_is_allowed_builtin_type_name(name) && name != "Callable" && name != "Signal" && name != "Object" && name != "RID") {
			return;
		}
		refuse(p_call, vformat(R"(the function "%s" is not available.)", name));
	}

	// Every walk of the tree from here on recurses once a level, so the depth is bounded before the analyzer sees it.
	void node(const Parser::Node *p_node) {
		if (p_node == nullptr || too_deep) {
			return;
		}
		if (depth >= GDScriptSafeMode::MAX_TREE_DEPTH) {
			// Said in both passes' place: the first one stops here too.
			too_deep = true;
			errors.push_back(Pair<int, String>(p_node->start_line, "Safe mode: nested too deeply."));
			return;
		}
		depth++;
		deepest = MAX(deepest, depth);
		visit(p_node);
		depth--;
	}

	void visit(const Parser::Node *p_node) {
		if (p_node->is_expression()) {
			annotations(p_node);
		}
		switch (p_node->type) {
			case Parser::Node::ARRAY:
				for (const Parser::ExpressionNode *E : static_cast<const Parser::ArrayNode *>(p_node)->elements) {
					node(E);
				}
				break;
			case Parser::Node::ASSERT:
				node(static_cast<const Parser::AssertNode *>(p_node)->condition);
				node(static_cast<const Parser::AssertNode *>(p_node)->message);
				break;
			case Parser::Node::ASSIGNMENT:
				node(static_cast<const Parser::AssignmentNode *>(p_node)->assignee);
				node(static_cast<const Parser::AssignmentNode *>(p_node)->assigned_value);
				break;
			case Parser::Node::AWAIT:
				node(static_cast<const Parser::AwaitNode *>(p_node)->to_await);
				break;
			case Parser::Node::BINARY_OPERATOR:
				node(static_cast<const Parser::BinaryOpNode *>(p_node)->left_operand);
				node(static_cast<const Parser::BinaryOpNode *>(p_node)->right_operand);
				break;
			case Parser::Node::CALL:
				call(static_cast<const Parser::CallNode *>(p_node));
				break;
			case Parser::Node::CAST:
				node(static_cast<const Parser::CastNode *>(p_node)->operand);
				type(static_cast<const Parser::CastNode *>(p_node)->cast_type);
				break;
			case Parser::Node::CONSTANT:
				annotations(p_node);
				assignable(static_cast<const Parser::ConstantNode *>(p_node));
				break;
			case Parser::Node::DICTIONARY: {
				const Parser::DictionaryNode *dictionary = static_cast<const Parser::DictionaryNode *>(p_node);
				for (const Parser::DictionaryNode::Pair &E : dictionary->elements) {
					// In `{ key = value }` the key is a string that looks like a name.
					if (dictionary->style != Parser::DictionaryNode::LUA_TABLE || E.key == nullptr || E.key->type != Parser::Node::IDENTIFIER) {
						node(E.key);
					}
					node(E.value);
				}
			} break;
			case Parser::Node::FOR: {
				const Parser::ForNode *loop = static_cast<const Parser::ForNode *>(p_node);
				annotations(p_node);
				declare(loop->variable);
				type(loop->datatype_specifier);
				node(loop->list);
				node(loop->loop);
			} break;
			case Parser::Node::IDENTIFIER:
				use(static_cast<const Parser::IdentifierNode *>(p_node));
				break;
			case Parser::Node::IF:
				annotations(p_node);
				node(static_cast<const Parser::IfNode *>(p_node)->condition);
				node(static_cast<const Parser::IfNode *>(p_node)->true_block);
				node(static_cast<const Parser::IfNode *>(p_node)->false_block);
				break;
			case Parser::Node::LAMBDA:
				function(static_cast<const Parser::LambdaNode *>(p_node)->function);
				break;
			case Parser::Node::MATCH: {
				const Parser::MatchNode *match = static_cast<const Parser::MatchNode *>(p_node);
				annotations(p_node);
				node(match->test);
				for (const Parser::MatchBranchNode *B : match->branches) {
					node(B);
				}
			} break;
			case Parser::Node::MATCH_BRANCH: {
				const Parser::MatchBranchNode *branch = static_cast<const Parser::MatchBranchNode *>(p_node);
				annotations(p_node);
				for (const Parser::PatternNode *P : branch->patterns) {
					node(P);
				}
				node(branch->guard_body);
				node(branch->block);
			} break;
			case Parser::Node::PATTERN: {
				const Parser::PatternNode *pattern = static_cast<const Parser::PatternNode *>(p_node);
				switch (pattern->pattern_type) {
					case Parser::PatternNode::PT_EXPRESSION:
						node(pattern->expression);
						break;
					case Parser::PatternNode::PT_BIND:
						declare(pattern->bind);
						break;
					case Parser::PatternNode::PT_ARRAY:
						for (const Parser::PatternNode *P : pattern->array) {
							node(P);
						}
						break;
					case Parser::PatternNode::PT_DICTIONARY:
						for (const Parser::PatternNode::Pair &E : pattern->dictionary) {
							node(E.key);
							node(E.value_pattern);
						}
						break;
					case Parser::PatternNode::PT_LITERAL:
					case Parser::PatternNode::PT_REST:
					case Parser::PatternNode::PT_WILDCARD:
						break;
				}
			} break;
			case Parser::Node::RETURN:
				annotations(p_node);
				node(static_cast<const Parser::ReturnNode *>(p_node)->return_value);
				break;
			case Parser::Node::SUBSCRIPT: {
				const Parser::SubscriptNode *subscript = static_cast<const Parser::SubscriptNode *>(p_node);
				node(subscript->base);
				if (!subscript->is_attribute) {
					node(subscript->index);
				} else if (!collecting && subscript->attribute) {
					// The analyzer runs methods of constant values, so these are refused before it does.
					if (_is_denied_value_method(subscript->attribute->name)) {
						refuse(subscript, vformat(R"("%s" is not available.)", subscript->attribute->name));
					}
					if (subscript->base && subscript->base->type == Parser::Node::IDENTIFIER) {
						const StringName &base = static_cast<const Parser::IdentifierNode *>(subscript->base)->name;
						if (base == "Callable" || base == "Signal") {
							refuse(subscript, vformat(R"("%s.%s" is not available.)", base, subscript->attribute->name));
						}
					}
				}
			} break;
			case Parser::Node::SUITE:
				for (const Parser::Node *S : static_cast<const Parser::SuiteNode *>(p_node)->statements) {
					if (S->type == Parser::Node::VARIABLE) {
						variable(static_cast<const Parser::VariableNode *>(S));
					} else {
						if (!S->is_expression() && S->type != Parser::Node::CONSTANT && S->type != Parser::Node::FOR && S->type != Parser::Node::IF && S->type != Parser::Node::MATCH && S->type != Parser::Node::RETURN) {
							annotations(S);
						}
						node(S);
					}
				}
				break;
			case Parser::Node::TERNARY_OPERATOR:
				node(static_cast<const Parser::TernaryOpNode *>(p_node)->condition);
				node(static_cast<const Parser::TernaryOpNode *>(p_node)->true_expr);
				node(static_cast<const Parser::TernaryOpNode *>(p_node)->false_expr);
				break;
			case Parser::Node::TYPE_TEST:
				node(static_cast<const Parser::TypeTestNode *>(p_node)->operand);
				type(static_cast<const Parser::TypeTestNode *>(p_node)->test_type);
				break;
			case Parser::Node::UNARY_OPERATOR:
				node(static_cast<const Parser::UnaryOpNode *>(p_node)->operand);
				break;
			case Parser::Node::WHILE:
				annotations(p_node);
				node(static_cast<const Parser::WhileNode *>(p_node)->condition);
				node(static_cast<const Parser::WhileNode *>(p_node)->loop);
				break;
			case Parser::Node::BREAK:
			case Parser::Node::CONTINUE:
			case Parser::Node::LITERAL:
			case Parser::Node::PASS:
			case Parser::Node::SELF:
				break;
			// Refused: they reach outside, or are not expected here.
			case Parser::Node::GET_NODE:
				refuse(p_node, "the scene tree is not available.");
				break;
			case Parser::Node::PRELOAD:
				refuse(p_node, "\"preload\" is not available.");
				break;
			default:
				refuse(p_node, "this statement is not available.");
				break;
		}
	}
};

} // namespace

bool GDScriptSafeMode::check_syntax(const GDScriptParser &p_parser, List<Pair<int, String>> &r_errors) {
	SyntaxCheck check(r_errors);
	const GDScriptParser::ClassNode *tree = p_parser.get_tree();
	// First the names the script declares, then every use.
	check.class_node(tree, true);
	check.collecting = false;
	check.class_node(tree, true);
	if (p_parser.is_tool()) {
		r_errors.push_back(Pair<int, String>(1, "Safe mode: \"@tool\" is not available."));
	}
	return r_errors.is_empty();
}

/**** Layer 2: the running script ****/

static void _strike() {
	if (GDScriptSafeMode::budget.guard) {
		GDScriptSafeMode::budget.guard->note_refusal();
	}
}

static void _stop_entry() {
	GDScriptSafeMode::budget.steps = -1;
	GDScriptSafeMode::budget.left = 0;
	GDScriptSafeMode::budget.reported = true;
}

static const char *const WALK_REFUSED = "Safe mode: a container is too large to compare, hash, print or copy (containers that hold each other many times over?).";

// The walk ran out: refused once, and the entry is stopped.
static GDScriptSafeMode::Result _walk_refused(String &r_error) {
	Variant::walk_cut = false;
	Variant::walk_left = GDScriptSafeMode::WALK_LIMIT;
	_strike();
	_stop_entry();
	r_error = WALK_REFUSED;
	return GDScriptSafeMode::REFUSE;
}

bool GDScriptSafeMode::over_time() {
	Budget &b = budget;
	if (b.guard == nullptr || (++b.calls & 15) != 0) {
		return false;
	}
	if (b.guard->check_time(OS::get_singleton()->get_ticks_usec() - b.start_usec)) {
		return false;
	}
	_stop_entry();
	return true;
}

// The first quantum of an entry: small, so that a script whose every turn is expensive is looked at soon.
static constexpr int64_t FIRST_QUANTUM = 32;
// The largest: what a loop of cheap turns that suddenly turn expensive can run past its time.
static constexpr int64_t MAX_QUANTUM = 2048;

void GDScriptSafeMode::Entry::_start(int64_t p_budget, GDScriptSafeGuard *p_guard) {
	Budget &b = budget;
	if (b.depth > 0) {
		// Another guard's scripts, inside these: theirs is set aside until this entry ends.
		outer = memnew(Budget(b));
	}
	started = true;
	if (b.depth == 0) {
		Variant::walk_cut = false;
	}
	Variant::walk_left = WALK_LIMIT;
	b.guard = p_guard;
	b.reported = false;
	b.allocated = 0;
	b.calls = 0;
	if (p_guard == nullptr) {
		b.quantum = 0;
		b.steps = p_budget;
		b.left = 0;
		b.start_usec = 0;
		return;
	}
	b.quantum = FIRST_QUANTUM;
	b.steps = MIN(FIRST_QUANTUM, p_budget);
	b.left = p_budget - b.steps;
	b.start_usec = OS::get_singleton()->get_ticks_usec();
	b.last_look_usec = b.start_usec;
}

bool GDScriptSafeMode::is_running() {
	return budget.depth > budget.host_depth;
}

int GDScriptSafeMode::enter_host() {
	const int previous = budget.host_depth;
	budget.host_depth = budget.depth;
	return previous;
}

void GDScriptSafeMode::leave_host(int p_previous) {
	budget.host_depth = p_previous;
}

void GDScriptSafeMode::Entry::_leave() {
	Budget &b = budget;
	// A walk that ran out with no instruction after it to say so.
	if (unlikely(Variant::walk_cut)) {
		Variant::walk_cut = false;
		_strike();
		ERR_PRINT(WALK_REFUSED);
	}
	if (outer == nullptr) {
		Variant::walk_left = INT64_MAX;
	}
	uint64_t used = 0;
	if (b.guard != nullptr) {
		used = OS::get_singleton()->get_ticks_usec() - b.start_usec;
		GDScriptSafeGuard *guard = b.guard;
		b.guard = nullptr;
		guard->end_entry(used, b.allocated);
	}
	if (outer != nullptr) {
		const int depth = b.depth;
		b = *outer;
		b.depth = depth;
		// The time the inner scripts took is theirs, not these ones'.
		b.start_usec += used;
		b.last_look_usec += used;
		memdelete(outer);
		outer = nullptr;
	}
}

bool GDScriptSafeMode::Entry::_too_deep() {
	ERR_PRINT("Safe mode: too many nested calls.");
	return false;
}

GDScriptSafeMode::Result GDScriptSafeMode::refuse_size(String &r_error) {
	r_error = "Safe mode: too much memory (a very large String or array).";
	_strike();
	return REFUSE;
}

GDScriptSafeMode::Result GDScriptSafeMode::out_of_budget(String &r_error) {
	if (budget.reported) {
		return STOP;
	}
	budget.reported = true;
	budget.steps = -1;
	_strike();
	r_error = "Safe mode: the instruction budget ran out (an endless loop?).";
	return REFUSE;
}

bool GDScriptSafeMode::refill() {
	Budget &b = budget;
	if (b.left <= 0) {
		return false;
	}
	if (unlikely(Variant::walk_cut)) {
		// A walk gave up with no checked instruction after it: the loops and calls end here.
		String error;
		_walk_refused(error);
		ERR_PRINT(error);
		return false;
	}
	if (b.guard != nullptr) {
		Variant::walk_left = WALK_LIMIT; // The clock is looked at here, so the walks start over.
	}
	if (b.guard != nullptr) {
		const uint64_t now = OS::get_singleton()->get_ticks_usec();
		if (!b.guard->check_time(now - b.start_usec)) {
			// The guard has said why: nothing more to report.
			_stop_entry();
			return false;
		}
		// Keep the reads about `LOOK_EVERY_USEC` apart, whatever a step of this script costs.
		const uint64_t since = now - b.last_look_usec;
		b.last_look_usec = now;
		if (since < LOOK_EVERY_USEC / 2) {
			b.quantum = MIN(b.quantum * 2, MAX_QUANTUM);
		} else if (since > LOOK_EVERY_USEC * 2) {
			b.quantum = MAX(int64_t(1), int64_t(b.quantum * LOOK_EVERY_USEC / since));
		}
	}
	const int64_t more = b.guard != nullptr ? MIN(b.quantum, b.left) : b.left;
	b.left -= more;
	b.steps += more;
	return b.steps >= 0;
}

bool GDScriptSafeMode::is_trapping_division(const Variant &p_left, const Variant &p_right) {
	const Variant::Type left = p_left.get_type();
	const Variant::Type right = p_right.get_type();
	if (left == Variant::INT) {
		return right == Variant::INT && int64_t(p_right) == -1 && int64_t(p_left) == INT64_MIN;
	}
	if (left != Variant::VECTOR2I && left != Variant::VECTOR3I && left != Variant::VECTOR4I) {
		return false;
	}
	const Vector4i dividend = left == Variant::VECTOR4I ? Vector4i(p_left) : (left == Variant::VECTOR3I ? Vector4i(Vector3i(p_left).x, Vector3i(p_left).y, Vector3i(p_left).z, 0) : Vector4i(Vector2i(p_left).x, Vector2i(p_left).y, 0, 0));
	Vector4i divisor;
	if (right == Variant::INT) {
		const int32_t value = int32_t(int64_t(p_right));
		divisor = Vector4i(value, value, value, value);
	} else if (right == left) {
		divisor = left == Variant::VECTOR4I ? Vector4i(p_right) : (left == Variant::VECTOR3I ? Vector4i(Vector3i(p_right).x, Vector3i(p_right).y, Vector3i(p_right).z, 0) : Vector4i(Vector2i(p_right).x, Vector2i(p_right).y, 0, 0));
	}
	for (int i = 0; i < 4; i++) {
		if (divisor[i] == -1 && dividend[i] == INT32_MIN) {
			return true;
		}
	}
	return false;
}

bool GDScriptSafeMode::is_plain_opcode(int p_opcode) {
	switch (p_opcode) {
		case GDScriptFunction::OPCODE_ASSIGN:
		case GDScriptFunction::OPCODE_ASSIGN_NULL:
		case GDScriptFunction::OPCODE_ASSIGN_TRUE:
		case GDScriptFunction::OPCODE_ASSIGN_FALSE:
		case GDScriptFunction::OPCODE_ASSIGN_TYPED_BUILTIN:
		case GDScriptFunction::OPCODE_ASSIGN_TYPED_ARRAY:
		case GDScriptFunction::OPCODE_ASSIGN_TYPED_DICTIONARY:
		case GDScriptFunction::OPCODE_ASSIGN_TYPED_NATIVE:
		case GDScriptFunction::OPCODE_ASSIGN_TYPED_SCRIPT:
		case GDScriptFunction::OPCODE_CAST_TO_BUILTIN:
		case GDScriptFunction::OPCODE_CAST_TO_NATIVE:
		case GDScriptFunction::OPCODE_CAST_TO_SCRIPT:
		case GDScriptFunction::OPCODE_TYPE_TEST_BUILTIN:
		case GDScriptFunction::OPCODE_TYPE_TEST_ARRAY:
		case GDScriptFunction::OPCODE_TYPE_TEST_DICTIONARY:
		case GDScriptFunction::OPCODE_TYPE_TEST_NATIVE:
		case GDScriptFunction::OPCODE_TYPE_TEST_SCRIPT:
		case GDScriptFunction::OPCODE_CONSTRUCT_ARRAY:
		case GDScriptFunction::OPCODE_CONSTRUCT_TYPED_ARRAY:
		case GDScriptFunction::OPCODE_CONSTRUCT_DICTIONARY:
		case GDScriptFunction::OPCODE_CONSTRUCT_TYPED_DICTIONARY:
		case GDScriptFunction::OPCODE_AWAIT: // A signal or a coroutine it already holds.
		case GDScriptFunction::OPCODE_AWAIT_RESUME:
		case GDScriptFunction::OPCODE_CREATE_LAMBDA:
		case GDScriptFunction::OPCODE_CREATE_SELF_LAMBDA:
		case GDScriptFunction::OPCODE_JUMP:
		case GDScriptFunction::OPCODE_JUMP_IF:
		case GDScriptFunction::OPCODE_JUMP_IF_NOT:
		case GDScriptFunction::OPCODE_JUMP_TO_DEF_ARGUMENT:
		case GDScriptFunction::OPCODE_JUMP_IF_SHARED:
		case GDScriptFunction::OPCODE_RETURN:
		case GDScriptFunction::OPCODE_RETURN_TYPED_BUILTIN:
		case GDScriptFunction::OPCODE_RETURN_TYPED_ARRAY:
		case GDScriptFunction::OPCODE_RETURN_TYPED_DICTIONARY:
		case GDScriptFunction::OPCODE_RETURN_TYPED_NATIVE:
		case GDScriptFunction::OPCODE_RETURN_TYPED_SCRIPT:
		case GDScriptFunction::OPCODE_ITERATE_BEGIN_RANGE:
		case GDScriptFunction::OPCODE_ITERATE_RANGE:
		case GDScriptFunction::OPCODE_ASSERT:
		case GDScriptFunction::OPCODE_BREAKPOINT:
		case GDScriptFunction::OPCODE_LINE:
		case GDScriptFunction::OPCODE_END:
			return true;
		default:
			return false;
	}
}

// Which GDScript file a script belongs to.
static const GDScript *_root_of(const GDScript *p_script) {
	const GDScript *script = p_script;
	while (script && !script->is_root_script()) {
		script = script->get_owner_script();
	}
	return script;
}

enum Access {
	ACCESS_CALL,
	ACCESS_GET,
	ACCESS_SET,
};

namespace {

bool _native_allows(const Object *p_object, const StringName &p_name, Access p_access) {
	const GDScriptSafeMode::NativeClass *native = GDScriptSafeMode::find_native_class(p_object->get_class_name());
	if (native == nullptr || (native->gate && !native->gate(p_object))) {
		return false;
	}
	switch (p_access) {
		case ACCESS_CALL:
			return native->methods.has(p_name);
		case ACCESS_GET:
			return native->properties.has(p_name);
		default:
			return native->writable_properties.has(p_name);
	}
}

// Whether `p_base.p_name` may be called, read or written. `p_args` are the arguments of a call.
bool _allows(const GDScript *p_root, const Variant *p_base, const StringName &p_name, Access p_access,
		const Variant *const *p_args = nullptr, int p_argcount = 0) {
	switch (p_base->get_type()) {
		case Variant::OBJECT:
			break;
		case Variant::DICTIONARY:
			return true; // A key, or a method of Dictionary.
		case Variant::CALLABLE:
			return p_access == ACCESS_CALL && GDScriptSafeMode::is_allowed_callable_method(p_name);
		case Variant::SIGNAL: {
			if (p_access != ACCESS_CALL) {
				return false;
			}
			if (GDScriptSafeMode::is_plain_signal_method(p_name)) {
				return true;
			}
			if (p_name == "connect") {
				// A deferred connection that emits again would keep the message queue from ever emptying.
				const int64_t safe_flags = Object::CONNECT_ONE_SHOT | Object::CONNECT_REFERENCE_COUNTED;
				return p_argcount < 2 || (p_args[1]->get_type() == Variant::INT && (int64_t(*p_args[1]) & ~safe_flags) == 0);
			}
			if (p_name == "emit" || p_name == "get_connections") {
				// Only the script's own signals: not the game's, and not the list of who else listens.
				const Object *object = Signal(*p_base).get_object();
				if (object == nullptr) {
					return false;
				}
				const Ref<GDScript> script = object->get_script();
				return script.is_valid() && _root_of(script.ptr()) == p_root && script->has_script_signal(Signal(*p_base).get_name());
			}
			return false;
		}
		default:
			if (p_access == ACCESS_CALL) {
				return !_is_denied_value_method(p_name);
			}
			// Properties only. A method taken as a value (`array.map`) can be made to call itself with no script
			// function between, which no budget sees and which overflows the engine's own stack.
			return !Variant::has_builtin_method(p_base->get_type(), p_name);
	}

	bool freed = false;
	Object *object = p_base->get_validated_object_with_check(freed);
	if (object == nullptr) {
		return false;
	}
	if (p_name == "free") {
		return false; // Handled by `Object` itself, whatever the script declares.
	}

	// A class of this file: `Inner.new()`, its static functions, constants and static variables.
	const GDScript *klass = Object::cast_to<GDScript>(object);
	if (klass) {
		if (_root_of(klass) != p_root) {
			return false;
		}
		return p_root->safe_mode_class_has(klass, p_name, p_access == ACCESS_CALL, p_access == ACCESS_SET);
	}

	// An object the game handed in: a stand-in with what the object's script declares (gdscript_safe_grants.h).
	const GDScriptSafeProxy *proxy = Object::cast_to<GDScriptSafeProxy>(object);
	if (proxy) {
		return p_access != ACCESS_SET && p_root->safe_mode_is_granted(object) &&
				(proxy->has_granted_method(p_name) || (p_access == ACCESS_GET && proxy->has_granted_signal(p_name)));
	}

	ScriptInstance *instance = object->get_script_instance();
	if (instance == nullptr) {
		return _native_allows(object, p_name, p_access); // A bare engine object: only what is listed for its class.
	}
	const Ref<Script> any_script = instance->get_script();
	const GDScript *script = Object::cast_to<GDScript>(any_script.ptr());
	if (script && _root_of(script) == p_root) {
		// Its own, or what the engine class it extends is listed to give.
		return p_root->safe_mode_instance_has(script, p_name, p_access == ACCESS_CALL, p_access == ACCESS_SET) ||
				_native_allows(object, p_name, p_access);
	}

	return false; // Another script's object, or one of the engine's that was never granted.
}

// Refuses an operation that would make a value too large, or take this entry past its memory.
GDScriptSafeMode::Result _charge(int64_t p_bytes, String &r_error) {
	if (likely(p_bytes == 0)) {
		return GDScriptSafeMode::ALLOW;
	}
	const int64_t limit = GDScriptSafeMode::budget.guard ? GDScriptSafeMode::budget.guard->get_limits().memory_bytes : GDScriptSafeGuard::Limits().memory_bytes;
	if (p_bytes < 0 || (GDScriptSafeMode::budget.allocated += p_bytes) > limit) {
		return GDScriptSafeMode::refuse_size(r_error);
	}
	return GDScriptSafeMode::ALLOW;
}

} // namespace

GDScriptSafeMode::Result GDScriptSafeMode::check_instruction(const GDScript *p_script, int p_opcode, const int *p_code,
		Variant *const *p_addresses, const StringName *p_names, const GDScriptUtilityFunctions::FunctionPtr *p_gds_utilities, String &r_error) {
	const auto operand = [&](int p_offset) -> const Variant * {
		const int address = p_code[p_offset];
		return &p_addresses[(address & GDScriptFunction::ADDR_TYPE_MASK) >> GDScriptFunction::ADDR_BITS][address & GDScriptFunction::ADDR_MASK];
	};
	const auto refuse_member = [&](const Variant *p_base, const String &p_name) -> Result {
		String base = Variant::get_type_name(p_base->get_type());
		const Object *object = p_base->get_type() == Variant::OBJECT ? p_base->get_validated_object() : nullptr;
		if (object) {
			base = object->get_class();
		}
		r_error = vformat(R"(Safe mode: "%s" of %s is not available.)", p_name, base);
		_strike();
		return REFUSE;
	};

	// A walk of containers gave up (`Variant::walk_left`): what it answered is wrong, so the function ends here.
	if (unlikely(Variant::walk_cut)) {
		return _walk_refused(r_error);
	}

	// Instructions that cannot reach anything: control flow, assignment, type checks and plain construction.
	if (is_plain_opcode(p_opcode)) {
		return ALLOW;
	}

	switch (p_opcode) {
		case GDScriptFunction::OPCODE_OPERATOR: {
			// `"name" in object` reads the property, which runs its getter.
			const Variant *right = operand(2);
			if (p_code[4] == Variant::OP_IN && right->get_type() == Variant::OBJECT) {
				const Variant *left = operand(1);
				const StringName name = left->is_string() ? StringName(*left) : StringName();
				if (name == StringName() || !_allows(_root_of(p_script), right, name, ACCESS_GET)) {
					return refuse_member(right, "in");
				}
			}
			if (p_code[4] == Variant::OP_ADD || p_code[4] == Variant::OP_MODULE) {
				return _charge(GDScriptSafeGuard::estimate_operator(p_code[4], *operand(1), *right), r_error);
			}
			return ALLOW;
		}

		case GDScriptFunction::OPCODE_GET_MEMBER: {
			// A property of the script's own engine class, such as `host`.
			const StringName &name = p_names[p_code[2]];
			const GDScriptSafeMode::NativeClass *native = find_native_class(p_script->get_instance_base_type());
			if (native == nullptr || !native->properties.has(name)) {
				r_error = vformat(R"(Safe mode: "%s" is not available.)", name);
				_strike();
				return REFUSE;
			}
			return ALLOW;
		}

		case GDScriptFunction::OPCODE_GET_NAMED:
		case GDScriptFunction::OPCODE_SET_NAMED: {
			const Variant *base = operand(1);
			const StringName &name = p_names[p_code[3]];
			if (base->get_type() == Variant::NIL) {
				return ALLOW; // Fails by itself.
			}
			if (!_allows(_root_of(p_script), base, name, p_opcode == GDScriptFunction::OPCODE_GET_NAMED ? ACCESS_GET : ACCESS_SET)) {
				return refuse_member(base, name);
			}
			return ALLOW;
		}

		case GDScriptFunction::OPCODE_GET_KEYED:
		case GDScriptFunction::OPCODE_SET_KEYED: {
			const Variant *base = operand(1);
			const Variant *key = operand(2);
			const Variant::Type type = base->get_type();
			if (type == Variant::OBJECT || type == Variant::CALLABLE || type == Variant::SIGNAL || (type != Variant::DICTIONARY && key->is_string())) {
				const StringName name = key->is_string() ? StringName(*key) : StringName();
				if (name == StringName() || !_allows(_root_of(p_script), base, name, p_opcode == GDScriptFunction::OPCODE_GET_KEYED ? ACCESS_GET : ACCESS_SET)) {
					return refuse_member(base, key->operator String());
				}
			}
			return ALLOW;
		}

		case GDScriptFunction::OPCODE_GET_STATIC_VARIABLE:
		case GDScriptFunction::OPCODE_SET_STATIC_VARIABLE: {
			const GDScript *klass = Object::cast_to<GDScript>(operand(2)->get_validated_object());
			if (klass == nullptr || _root_of(klass) != _root_of(p_script)) {
				_strike();
				r_error = "Safe mode: a static variable of another script.";
				return REFUSE;
			}
			return ALLOW;
		}

		case GDScriptFunction::OPCODE_ITERATE_BEGIN:
		case GDScriptFunction::OPCODE_ITERATE: {
			// Iterating an object calls its `_iter_init` and `_iter_next`.
			const Variant *container = operand(2);
			if (container->get_type() == Variant::OBJECT && !_allows(_root_of(p_script), container, SNAME("_iter_init"), ACCESS_CALL)) {
				return refuse_member(container, "_iter_init");
			}
			return ALLOW;
		}

		default:
			break;
	}

	// The instructions below have a list of arguments: the count, the addresses, then their own operands.
	const int count = p_code[1];
	const int *rest = p_code + 1 + count;
	const auto argument = [&](int p_index) -> const Variant * {
		return operand(2 + p_index);
	};

	switch (p_opcode) {
		case GDScriptFunction::OPCODE_CALL:
		case GDScriptFunction::OPCODE_CALL_RETURN:
		case GDScriptFunction::OPCODE_CALL_ASYNC: {
			const int argc = rest[1];
			const StringName &name = p_names[rest[2]];
			const Variant *base = argument(argc);
			const Variant *args[3] = { argc >= 1 ? argument(0) : nullptr, argc >= 2 ? argument(1) : nullptr, argc >= 3 ? argument(2) : nullptr };
			if (base->get_type() == Variant::NIL) {
				return ALLOW; // Fails by itself.
			}
			if (!_allows(_root_of(p_script), base, name, ACCESS_CALL, args, argc)) {
				return refuse_member(base, name);
			}
			if (over_time()) {
				return STOP;
			}
			return base->get_type() == Variant::OBJECT ? ALLOW : _charge(GDScriptSafeGuard::estimate_call(*base, name, args, MIN(argc, 3)), r_error);
		}
		case GDScriptFunction::OPCODE_CALL_SELF_BASE: {
			// `super.name()`: a function of a script below, never the engine's.
			const StringName &name = p_names[rest[2]];
			if (name != StringName("_init") && !p_script->safe_mode_base_has(name)) {
				_strike();
				r_error = vformat(R"(Safe mode: "super.%s" is not available.)", name);
				return REFUSE;
			}
			return ALLOW;
		}
		case GDScriptFunction::OPCODE_CALL_UTILITY: {
			const StringName &name = p_names[rest[2]];
			if (!_is_allowed_utility(name)) {
				_strike();
				r_error = vformat(R"(Safe mode: "%s" is not available.)", name);
				return REFUSE;
			}
			if (budget.guard && _is_log_utility(name)) {
				int64_t characters = 0;
				for (int i = 0; i < rest[1]; i++) {
					const Variant *value = argument(i);
					characters += value->is_string() ? String(*value).length() : 16;
				}
				if (!budget.guard->note_log(characters)) {
					_stop_entry();
					return STOP;
				}
			}
			return ALLOW;
		}
		case GDScriptFunction::OPCODE_CALL_GDSCRIPT_UTILITY: {
			// `convert(object, TYPE_RID)` runs the object's `get_rid`, unchecked.
			if (p_gds_utilities[rest[2]] == GDScriptUtilityFunctions::get_function("convert") && rest[1] == 2 && argument(0)->get_type() == Variant::OBJECT && argument(1)->get_type() == Variant::INT && int64_t(*argument(1)) == Variant::RID) {
				_strike();
				r_error = "Safe mode: an object cannot be turned into a RID.";
				return REFUSE;
			}
			static const char *allowed[] = { "convert", "char", "ord", "range", "Color8", "len", "is_instance_of" };
			const GDScriptUtilityFunctions::FunctionPtr function = p_gds_utilities[rest[2]];
			for (const char *E : allowed) {
				if (function == GDScriptUtilityFunctions::get_function(E)) {
					if (function == GDScriptUtilityFunctions::get_function("range")) {
						const int argc = rest[1];
						const Variant *args[3] = { argc >= 1 ? argument(0) : nullptr, argc >= 2 ? argument(1) : nullptr, argc >= 3 ? argument(2) : nullptr };
						return _charge(GDScriptSafeGuard::estimate_range(args, argc), r_error);
					}
					return ALLOW;
				}
			}
			_strike();
			r_error = "Safe mode: a GDScript function that is not available.";
			return REFUSE;
		}
		case GDScriptFunction::OPCODE_CALL_BUILTIN_STATIC: {
			const Variant::Type type = Variant::Type(rest[1]);
			const StringName &name = p_names[rest[2]];
			if (type == Variant::CALLABLE || type == Variant::SIGNAL || type == Variant::OBJECT || _is_denied_value_method(name)) {
				_strike();
				r_error = vformat(R"(Safe mode: "%s.%s" is not available.)", Variant::get_type_name(type), name);
				return REFUSE;
			}
			return ALLOW;
		}
		case GDScriptFunction::OPCODE_CONSTRUCT: {
			const int argc = rest[1];
			const Variant::Type type = Variant::Type(rest[2]);
			// `Callable(object, "name")` and `Signal(object, "name")` would name anything.
			if (type == Variant::OBJECT || ((type == Variant::CALLABLE || type == Variant::SIGNAL) && argc > 1)) {
				_strike();
				r_error = vformat("Safe mode: \"%s()\" is not available.", Variant::get_type_name(type));
				return REFUSE;
			}
			// A typed `Array` or `Dictionary` of RIDs would turn the objects put in it into RIDs (their `get_rid`).
			if ((type == Variant::ARRAY && argc == 4) || (type == Variant::DICTIONARY && argc == 7)) {
				for (int i = 1; i < argc; i += 3) {
					const Variant *element = argument(i);
					if (element->get_type() == Variant::INT && int64_t(*element) == Variant::RID) {
						_strike();
						r_error = "Safe mode: containers of RIDs are not available.";
						return REFUSE;
					}
				}
			}
			return ALLOW;
		}
		default:
			// Globals, engine method binds, native statics, validated calls and whatever upstream adds.
			_strike();
			r_error = vformat("Safe mode: instruction %d is not available.", p_opcode);
			return REFUSE;
	}
}

GDScriptSafeMode::Result GDScriptSafeMode::check_guard(const GDScript *p_script, const int *p_guard, Variant *const *p_addresses,
		const StringName *p_names, SafeNumeric<uint64_t> *r_cache, String &r_error) {
	// The full answer, from the instruction the guard stands before. Nothing is counted here.
	const int *code = p_guard + GUARD_SIZE;
	const Result result = check_instruction(p_script, code[0], code, p_addresses, p_names, nullptr, r_error);
	if (result != ALLOW) {
		return result;
	}

	// Remember it for an object. What a class of this file declares never changes, so the answer holds for every instance
	// of that class; any other answer (a class used as a value, an object the game handed in) holds for that one object.
	// All are remembered by instance id, which is never given out twice, not by address.
	const int address = p_guard[3];
	const Variant *base = &p_addresses[(address & GDScriptFunction::ADDR_TYPE_MASK) >> GDScriptFunction::ADDR_BITS][address & GDScriptFunction::ADDR_MASK];
	if (base->get_type() != Variant::OBJECT) {
		return ALLOW;
	}
	Object *object = base->get_validated_object();
	if (object == nullptr) {
		return ALLOW;
	}
	const NativeClass *native = find_native_class(object->get_class_name());
	if (native != nullptr && native->gate != nullptr) {
		// The gate answers for the object as it is now (an element's view may stop being sandboxed): ask every time.
		return ALLOW;
	}
	const GDScript *script = nullptr;
	ScriptInstance *instance = object->get_script_instance();
	if (instance && Object::cast_to<GDScript>(object) == nullptr) {
		const Ref<Script> any_script = instance->get_script();
		script = Object::cast_to<GDScript>(any_script.ptr());
	}
	if (script && _root_of(script) == _root_of(p_script)) {
		r_cache[0].set(uint64_t(script->get_instance_id()));
	} else {
		r_cache[1].set(uint64_t(object->get_instance_id()));
		// An object the game handed in. What it gives depends on the name (fixed here), on its script and on its
		// engine class, so the answer holds for every object of that script and class that the game hands in. Whether
		// an object was handed in is not remembered: the guard asks each time. Only where the object's engine class
		// is the one its script names, which the guard can compare without keeping a name.
		if (script && instance->get_language() == GDScriptLanguage::get_singleton() && !instance->is_placeholder() &&
				script->native.is_valid() && object->get_class_name() == script->native->get_name()) {
			r_cache[2].set(uint64_t(script->get_instance_id()));
		}
	}
	return ALLOW;
}
