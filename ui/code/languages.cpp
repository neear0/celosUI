#include "code.h"
#include "../basics.h"
#include <algorithm>
#include <cstring>
#include <iterator>
#include <memory>
#include <string>
#include <unordered_map>

// the languages: what their words are and how they differ. one that's used for the first time gets a table to look a word up in

using namespace celosia;
using namespace celosia::code;

namespace {
    constexpr std::string_view c_comment = "//", c_long_comment = "/* */", three_quotes = "\"\"\" \"\"\"", python_quotes = "\"\"\" \"\"\" ''' '''", one_quote = "\" \"", both_quotes = "\" \" ' '";
    constexpr unsigned long long c_like = one_letter | typed_names | angle_types | path_types;

    constexpr t_language python = {
        .names = "py python python3 py3 pyw pyi pyx gyp sconstruct wscript bzl bazel star starlark mojo",
        .keywords = "and as assert async await break class continue def del elif else except finally for from global if import in is lambda nonlocal not or pass raise return try while with yield",
        .types = "bool bytearray bytes complex dict float frozenset int list object set str tuple", .values = "True False None self cls",
        .names_too = "case match type", .comments = "#", .long_texts = python_quotes, .rules = at_names | big_types };
    constexpr t_language shell = {
        .names = "sh bash shell zsh ksh fish bashrc zshrc profile",
        .keywords = "break case continue coproc do done elif else end esac eval exec exit export fi for function if in local readonly return select set shift source switch then time trap typeset unset until while declare",
        .values = "true false", .comments = "#", .quotes = "", .long_texts = one_quote, .raw_texts = "' '", .rules = spaced_comments | dollar_names | commands | here_texts };
    constexpr t_language after_prompts(t_language of, std::string_view names) {
        of.names = names;
        of.rules |= prompts;
        return of;
    }

    constexpr t_language known[] = {
        { .names = "cpp c++ cc cxx c h hpp hh hxx inl ipp ino arduino cu cuda opencl ocl m mm objc objectivec objective-c objective-cpp objective-c++",
          .keywords = "alignas alignof and asm auto break case catch class co_await co_return co_yield concept const consteval constexpr constinit const_cast continue decltype default delete do dynamic_cast else "
                      "enum explicit export extern for friend goto if inline mutable namespace new noexcept not operator or private protected public register reinterpret_cast requires restrict return sizeof "
                      "static static_assert static_cast struct switch template this thread_local throw try typedef typeid typename union using virtual volatile while xor _Atomic _Generic _Noreturn _Static_assert "
                      "_Thread_local __attribute__ __declspec __stdcall __forceinline @interface @implementation @end @property @protocol @selector @class @synthesize @dynamic @public @private @protected @optional "
                      "@required @synchronized @autoreleasepool @try @catch @finally @throw @import @encode",
          .types = "bool char char8_t char16_t char32_t double float int long short signed unsigned void wchar_t size_t ssize_t ptrdiff_t intptr_t uintptr_t int8_t int16_t int32_t int64_t uint8_t uint16_t "
                   "uint32_t uint64_t _Bool id instancetype IBOutlet IBAction",
          .values = "true false nullptr NULL nil YES NO TRUE FALSE EOF",
          .names_too = "final import module override", .comments = c_comment, .long_comments = c_long_comment, .rules = c_like | hash_lines | raw_prefix | at_names },
        { .names = "cs csharp c# csx vala",
          .keywords = "abstract and as await base break case catch checked class const continue default delegate do else enum event explicit extern finally fixed for foreach goto if implicit in interface internal "
                      "is lock namespace new operator out override params private protected public readonly ref return sealed sizeof stackalloc static struct switch this throw try typeof unchecked unsafe using "
                      "virtual volatile while",
          .types = "bool byte char decimal double dynamic float int long nint nuint object sbyte short string uint ulong ushort void", .values = "true false null",
          .names_too = "add async by descending equals file from get global group init into join let nameof not on or orderby partial record remove required scoped select set value var when where with yield", .comments = c_comment,
          .long_comments = c_long_comment, .raw_texts = "\"\"\" \"\"\" @\" \" $@\" \"", .rules = one_letter | typed_names | angle_types | hash_lines | big_types },
        { .names = "java apex processing pde",
          .keywords = "abstract assert break case catch class const continue default do else enum extends final finally for goto if implements import instanceof interface native new package private protected "
                      "public return static strictfp super switch synchronized this throw throws transient try volatile while",
          .types = "boolean byte char double float int long short void", .values = "true false null",
          .names_too = "exports module non-sealed permits record requires sealed var yield", .comments = c_comment, .long_comments = c_long_comment, .long_texts = three_quotes,
          .rules = one_letter | typed_names | angle_types | at_names | big_types | dollar_letters },
        { .names = "js javascript mjs cjs jsx tsx javascriptreact typescriptreact node es6 qml",
          .keywords = "await break case catch class const continue debugger default delete do else enum export extends finally for function if implements import in instanceof interface let new private "
                      "protected public return static super switch this throw try typeof var void while with yield",
          .types = "any bigint boolean never number object string symbol unknown", .values = "true false null undefined NaN Infinity",
          .names_too = "abstract as asserts async declare from get global infer is keyof module namespace of override readonly satisfies set type", .comments = c_comment, .long_comments = c_long_comment,
          .rules = regular | code_in_texts | tags | angle_types | big_types | at_names | dollar_letters },
        { .names = "ts typescript mts cts", // <a>b is a cast in these, not a tag
          .keywords = "await break case catch class const continue debugger default delete do else enum export extends finally for function if implements import in instanceof interface let new private "
                      "protected public return static super switch this throw try typeof var void while with yield",
          .types = "any bigint boolean never number object string symbol unknown", .values = "true false null undefined NaN Infinity",
          .names_too = "abstract as asserts async declare from get global infer is keyof module namespace of override readonly satisfies set type", .comments = c_comment, .long_comments = c_long_comment,
          .rules = regular | code_in_texts | angle_types | big_types | at_names | dollar_letters },
        python,
        after_prompts(python, "pycon python-console python-repl ipython"),
        { .names = "rs rust ron",
          .keywords = "as async await break const continue crate dyn else enum extern fn for if impl in let loop match mod move mut pub ref return static struct super trait type unsafe use where while yield",
          .types = "bool char f32 f64 i8 i16 i32 i64 i128 isize str u8 u16 u32 u64 u128 usize Self", .values = "true false self None",
          .names_too = "macro_rules union", .comments = c_comment, .long_comments = c_long_comment, .quotes = "'", .long_texts = one_quote,
          .rules = one_letter | angle_types | path_types | big_types | nested_comments | hash_texts | hash_attributes | end_marks },
        { .names = "go golang",
          .keywords = "break case chan const continue default defer else fallthrough for func go goto if import interface map package range return select struct switch type var",
          .types = "any bool byte comparable complex64 complex128 error float32 float64 int int8 int16 int32 int64 rune string uint uint8 uint16 uint32 uint64 uintptr", .values = "true false nil iota",
          .comments = c_comment, .long_comments = c_long_comment, .raw_texts = "` `", .rules = one_letter },
        shell,
        after_prompts(shell, "console terminal shellsession shell-session bash-session sh-session"),
        { .names = "ps1 powershell pwsh psm1 psd1",
          .keywords = "begin break catch class continue data do dynamicparam else elseif end enum exit filter finally for foreach from function if in param process return switch throw trap try until using while "
                      "-and -as -band -bnot -bor -contains -eq -f -ge -gt -in -is -isnot -join -le -like -lt -match -ne -not -notcontains -notin -notlike -notmatch -or -replace -split -xor",
          .types = "string int bool array hashtable object", .values = "$true $false $null", .comments = "#", .long_comments = "<# #>", .long_texts = "@\" \"@ \" \"", .raw_texts = "@' '@ ' '",
          .rules = spaced_comments | dollar_names | dash_letters | any_case | doubled_quotes | code_after_dollar },
        { .names = "bat cmd batch dosbatch",
          .keywords = "call cd cls color copy defined del dir do echo else endlocal equ errorlevel exist exit for geq goto gtr if in leq lss md mkdir move neq not off on pause popd pushd rd ren rmdir set setlocal shift "
                      "start title type ver xcopy",
          .comments = "rem :: @rem", .quotes = "\"", .rules = any_case | spaced_comments | doubled_quotes | percent_names },
        { .names = "sql mysql pgsql postgres postgresql sqlite plsql tsql mssql ddl",
          .keywords = "add after all alter analyze and any as asc begin before between by cascade case cast catch check collate column commit conflict constraint create cross current cursor database declare default "
                      "deferrable delete desc distinct do drop each else elsif end except exec execute exists explain fetch filter first following for foreign from full function generated grant group having if "
                      "goto ignore ilike immutable in index inner insert instead intersect into is isolation join key language last lateral left level like limit loop materialized merge natural no not nothing nulls of offset on only "
                      "or order outer over partition pragma preceding primary print procedure range recursive references release rename replace restrict return returning returns revoke right rollback row rows savepoint "
                      "schema select set show stable start strict table temp temporary then ties to top tran transaction trigger truncate try unbounded union unique update using vacuum values view when where while window with without",
          .types = "bigint bigserial binary bit blob boolean bool bytea char character date datetime decimal double enum float int integer interval json jsonb money nchar numeric nvarchar precision real serial "
                   "smallint text time timestamp timestamptz tinyint uuid varbinary varchar xml",
          .values = "true false null", .comments = "--", .long_comments = c_long_comment, .quotes = "\" `", .raw_texts = "' '", .rules = any_case | at_names | dollar_names | doubled_quotes },
        { .names = "json jsonc json5 hjson geojson webmanifest ipynb jsonl ndjson", .values = "true false null NaN Infinity", .comments = c_comment, .long_comments = c_long_comment, .rules = keys },
        { .names = "html htm xhtml html5 vue svelte astro jinja jinja2 j2 twig liquid handlebars hbs mustache erb ejs jsp cshtml razor", .reader = e_reader::markup },
        { .names = "xml svg xaml xsd xsl xslt plist rss atom vcxproj csproj props targets filters resx wsdl kml mathml", .reader = e_reader::markup },
        { .names = "css scss sass less",
          .keywords = "@charset @container @extend @font-face @forward @function @if @else @for @each @while @import @include @keyframes @layer @media @mixin @namespace @page @property @return @supports @use !important "
                      "from to and not only",
          .comments = c_comment, .long_comments = c_long_comment, .rules = dash_letters, .reader = e_reader::css },
        { .names = "yaml yml docker-compose", .values = "true false null yes no on off True False Null Yes No On Off TRUE FALSE NULL", .comments = "#", .rules = spaced_comments, .reader = e_reader::yaml },
        { .names = "toml ini cfg conf config properties env dotenv editorconfig gitconfig desktop service lock", .values = "true false on off yes no null inf nan", .comments = "# ;", .long_texts = three_quotes,
          .raw_texts = "''' '''", .rules = spaced_comments, .reader = e_reader::settings },
        { .names = "php php3 phtml",
          .keywords = "abstract and as break callable case catch class clone const continue declare default die do echo else elseif empty enddeclare endfor endforeach endif endswitch endwhile exit extends final "
                      "finally fn for foreach function global goto if implements include include_once instanceof insteadof interface isset namespace new or print private protected public require require_once "
                      "return static switch throw trait try unset use var while xor yield",
          .types = "array bool float int iterable mixed never object self parent string void", .values = "true false null TRUE FALSE NULL",
          .names_too = "enum from list match readonly", .comments = "// #", .long_comments = c_long_comment,
          .quotes = "", .long_texts = both_quotes, .rules = dollar_names | big_types | hash_attributes | here_texts, .reader = e_reader::php },
        { .names = "rb ruby gemfile rakefile podfile fastfile gemspec ru cr crystal",
          .keywords = "alias and begin break case class def defined? do else elsif end ensure extend for if in include module next not or private protected public raise redo require require_relative rescue "
                      "retry return self super then undef unless until when while yield attr_accessor attr_reader attr_writer",
          .values = "true false nil", .names_too = "abstract enum fun getter lib macro property setter struct", .comments = "#", .long_comments = "=begin =end", .quotes = "`", .long_texts = both_quotes,
          .rules = at_names | dollar_names | colon_names | end_marks | big_types | regular | here_texts | hash_in_texts | letter_quotes },
        { .names = "kt kotlin kts",
          .keywords = "constructor as break catch class continue do else finally for fun if in interface is object package private protected public return super this throw try typealias val var when while",
          .types = "Any Array Boolean Byte Char Double Float Int List Long Map Nothing Set Short String Unit", .values = "true false null",
          .names_too = "abstract actual annotation by companion const crossinline data enum expect external final get import infix init inline inner internal lateinit noinline open operator out "
                       "override reified sealed set suspend tailrec value vararg where", .comments = c_comment, .long_comments = c_long_comment,
          .raw_texts = three_quotes, .rules = one_letter | angle_types | at_names | big_types | nested_comments | dollar_in_texts },
        { .names = "swift swiftinterface",
          .keywords = "as associatedtype await break case catch class continue default defer deinit do else enum extension fallthrough fileprivate for func guard if import in init inout internal is let operator "
                      "precedencegroup private protocol public repeat rethrows return static struct subscript super switch throw throws try typealias var where while",
          .types = "Any AnyObject Bool Character Double Float Int String UInt Void Self", .values = "true false nil self",
          .names_too = "actor any async convenience dynamic final get indirect infix isolated lazy macro mutating nonisolated nonmutating open optional override postfix prefix required sending set some unowned "
                       "weak", .comments = c_comment, .long_comments = c_long_comment, .quotes = "\"",
          .long_texts = three_quotes, .rules = angle_types | at_names | big_types | nested_comments | hash_lines | hash_texts | slash_in_texts },
        { .names = "dart",
          .keywords = "assert await break case catch class const continue default do else enum final finally for if in is new rethrow return super switch this throw try var while with yield",
          .types = "bool double dynamic int num void", .values = "true false null",
          .names_too = "abstract as async base covariant deferred export extends extension external factory get implements import interface late library mixin on operator part required sealed set show static sync "
                       "typedef when", .comments = c_comment, .long_comments = c_long_comment, .long_texts = python_quotes,
          .rules = typed_names | angle_types | at_names | big_types | nested_comments | dollar_in_texts },
        { .names = "scala sc sbt",
          .keywords = "abstract case catch class def do else enum export extends final finally for forSome given if implicit import lazy match new object override package private protected return sealed super "
                      "then this throw trait try type val var while with yield",
          .types = "Any AnyRef Boolean Byte Char Double Float Int Long Nothing Short String Unit", .values = "true false null None",
          .names_too = "as derives end extension infix inline opaque open transparent using", .comments = c_comment, .long_comments = c_long_comment,
          .raw_texts = three_quotes, .rules = one_letter | at_names | big_types | nested_comments | dollar_in_texts },
        { .names = "groovy gradle jenkinsfile",
          .keywords = "abstract assert break case catch class const continue default do else enum extends final finally for goto if implements import instanceof interface native new package private protected "
                      "public return static strictfp super switch synchronized this throw throws transient try volatile while",
          .types = "boolean byte char double float int long short void", .values = "true false null",
          .names_too = "as def in trait var", .comments = c_comment, .long_comments = c_long_comment, .long_texts = python_quotes,
          .rules = typed_names | angle_types | at_names | big_types | dollar_in_texts | only_calls },
        { .names = "lua luau rockspec", .keywords = "and break do else elseif end for function goto if in local not or repeat return then until while", .values = "true false nil self", .comments = "--",
          .rules = bracket_texts },
        { .names = "r rscript rmd", .keywords = "break else for function if in library next repeat require return while", .values = "TRUE FALSE NULL NA NaN Inf T F", .comments = "#", .quotes = "`", .long_texts = both_quotes },
        { .names = "jl julia",
          .keywords = "abstract baremodule begin break catch const continue do else elseif end export finally for function global if import in isa let local macro module mutable primitive quote return struct try "
                      "type using where while",
          .values = "true false nothing missing", .comments = "#", .long_comments = "#= =#", .quotes = "'", .long_texts = "\"\"\" \"\"\" \" \"",
          .rules = one_letter | at_names | big_types | end_marks | nested_comments | dollar_in_texts | code_after_dollar },
        { .names = "pl perl pm t",
          .keywords = "and BEGIN END cmp continue die do else elsif eq eval for foreach ge given gt if last le local lt my ne next no not or our package print redo require return say state sub unless until use when while xor",
          .comments = "#", .long_comments = "= =cut", .quotes = "`", .long_texts = both_quotes, .rules = dollar_names | at_names | regular | here_texts | letter_quotes },
        { .names = "hlsl glsl vert frag comp geom tesc tese fx fxh hlsli slang usf ush shader wgsl metal cginc vs ps",
          .keywords = "attribute break case cbuffer const constant continue default discard do else flat fn for groupshared highp if in inout inline invariant layout let lowp mediump namespace nointerpolation out "
                      "packoffset precision register return row_major static struct switch technique threadgroup uniform using var varying void while",
          .types = "bool int uint half float double min16float float2 float3 float4 float2x2 float3x3 float4x4 float3x4 float4x3 half2 half3 half4 int2 int3 int4 uint2 uint3 uint4 bool2 bool3 bool4 vec2 vec3 "
                   "vec4 ivec2 ivec3 ivec4 uvec2 uvec3 uvec4 bvec2 bvec3 bvec4 mat2 mat3 mat4 sampler2D sampler3D samplerCube SamplerState SamplerComparisonState Texture1D Texture2D Texture3D TextureCube "
                   "Texture2DArray RWTexture2D Buffer RWBuffer StructuredBuffer RWStructuredBuffer ByteAddressBuffer image2D i32 u32 f32 f16",
          .values = "true false",
          .names_too = "buffer device fragment kernel linear precise sampler thread vertex", .comments = c_comment, .long_comments = c_long_comment, .rules = typed_names | angle_types | hash_lines | at_names },
        { .names = "cmake cmakelists.txt cmakelists",
          .keywords = "if elseif else endif foreach endforeach while endwhile function endfunction macro endmacro block endblock return break continue include find_package AND OR NOT STREQUAL EQUAL LESS GREATER "
                      "VERSION_LESS VERSION_GREATER VERSION_GREATER_EQUAL MATCHES DEFINED EXISTS TARGET IN_LIST PUBLIC PRIVATE INTERFACE",
          .values = "ON OFF TRUE FALSE", .comments = "#", .quotes = "", .long_texts = one_quote, .rules = dollar_names | bracket_texts },
        { .names = "make makefile mk mak gnumakefile ninja just justfile", .keywords = "ifeq ifneq ifdef ifndef else endif include define endef export override unexport vpath", .comments = "#",
          .rules = dollar_names | spaced_comments, .reader = e_reader::make },
        { .names = "dockerfile docker containerfile",
          .keywords = "ADD ARG AS CMD COPY ENTRYPOINT ENV EXPOSE FROM HEALTHCHECK LABEL MAINTAINER ONBUILD RUN SHELL STOPSIGNAL USER VOLUME WORKDIR", .comments = "#", .rules = spaced_comments | dollar_names, .reader = e_reader::docker },
        { .names = "nginx caddyfile nginxconf apache apacheconf htaccess sshconfig ssh_config sshd_config", .values = "on off yes no", .comments = "#",
          .rules = spaced_comments | dollar_names | dollar_in_texts | first_names },
        { .names = "tf terraform hcl tfvars", .keywords = "for in if else", .types = "string number bool list map set object any",
          .values = "true false null",
          .names_too = "resource data variable output provider module locals terraform for_each count depends_on", .comments = "# //", .long_comments = c_long_comment, .rules = here_texts | dollar_in_texts },
        { .names = "proto protobuf", .types = "bool bytes double fixed32 fixed64 float int32 int64 map sfixed32 sfixed64 sint32 sint64 string uint32 uint64", .values = "true false",
          .names_too = "enum extend extensions import message oneof option optional package public repeated required reserved returns rpc service stream syntax to", .comments = c_comment,
          .long_comments = c_long_comment, .rules = angle_types | big_types },
        { .names = "graphql gql graphqls", .types = "Boolean Float ID Int String", .values = "true false null",
          .names_too = "directive enum extend fragment implements input interface mutation on query repeatable scalar schema subscription type union", .comments = "#", .long_texts = three_quotes, .rules = dollar_names | at_names | big_types },
        { .names = "zig zon",
          .keywords = "align allowzero and anyframe asm async await break callconv catch comptime const continue defer else enum errdefer error export extern fn for if inline linksection noalias noinline "
                      "nosuspend opaque or orelse packed pub resume return struct suspend switch test threadlocal try union unreachable usingnamespace var volatile while",
          .types = "anyerror anyopaque anytype bool c_int comptime_float comptime_int f16 f32 f64 f128 i8 i16 i32 i64 i128 isize noreturn type u1 u8 u16 u32 u64 u128 usize void",
          .values = "true false null undefined", .comments = c_comment, .rules = one_letter | at_names | big_types | slash_lines },
        { .names = "sol solidity",
          .keywords = "abstract anonymous as assembly break calldata case catch constant constructor continue contract default delete do else emit enum event external fallback final for function if immutable "
                      "import indexed interface internal is library mapping memory modifier new override payable pragma private public pure receive return returns storage struct switch this throw try type "
                      "unchecked using view virtual while",
          .types = "address bool byte bytes bytes4 bytes32 int int256 string uint uint8 uint16 uint32 uint64 uint128 uint256", .values = "true false wei gwei ether seconds minutes hours days",
          .names_too = "error from revert", .comments = c_comment,
          .long_comments = c_long_comment, .rules = typed_names | big_types },
        { .names = "hs haskell lhs elm purs purescript", .keywords = "case class data default deriving do else family forall foreign if import in infix infixl infixr instance let module newtype of qualified then type where",
          .values = "True False Nothing otherwise", .names_too = "alias as exposing port", .comments = "--", .long_comments = "{- -}", .rules = one_letter | big_types | nested_comments },
        { .names = "ml mli ocaml",
          .keywords = "and as assert begin class constraint do done downto else end exception external for fun function functor if in include inherit initializer lazy let match method module mutable new nonrec "
                      "object of open or private rec sig struct then to try type val virtual when while with",
          .types = "array bool bytes char exn float int list option string unit", .values = "true false None", .long_comments = "(* *)", .quotes = "'", .long_texts = one_quote, .rules = one_letter | big_types | nested_comments },
        { .names = "fs fsharp f# fsx fsi",
          .keywords = "abstract and as assert async base begin class default delegate do done downcast downto elif else end exception extern finally fixed for fun function global if in inherit inline interface "
                      "internal lazy let match member module mutable namespace new not null of open or override private public rec return static struct task then to try type upcast use val void when while with yield",
          .types = "array bool byte char decimal double float int int64 list obj option seq single string uint unit", .values = "true false None", .comments = c_comment, .long_comments = "(* *)",
          .raw_texts = three_quotes, .rules = one_letter | big_types | angle_types | hash_lines | nested_comments },
        { .names = "ex exs elixir heex",
          .keywords = "after alias and case catch cond def defexception defguard defimpl defmacro defmodule defp defprotocol defstruct do else end fn for if import in not or quote raise receive require rescue "
                      "super try unless unquote use when with",
          .values = "true false nil", .comments = "#", .quotes = "'", .long_texts = "\"\"\" \"\"\" ''' ''' \" \"", .characters = "?", .rules = at_names | colon_names | end_marks | big_types | hash_in_texts },
        { .names = "erl erlang hrl", .keywords = "after and andalso band begin bnot bor bsl bsr bxor case catch cond div end fun if let maybe not of or orelse receive rem try when xor", .values = "true false undefined ok",
          .comments = "%", .quotes = "'", .long_texts = "\"\"\" \"\"\" \" \"", .characters = "$", .rules = big_types },
        { .names = "clj clojure cljs cljc edn",
          .keywords = "and case catch cond def defmacro defmulti defmethod defn defn- defonce defprotocol defrecord deftype do doseq dotimes finally fn for if if-let if-not import let letfn loop new ns or quote recur "
                      "reify require throw try use when when-let when-not while",
          .values = "true false nil", .comments = ";", .quotes = "", .long_texts = one_quote, .characters = "\\", .rules = dash_letters | colon_names | end_marks },
        { .names = "lisp cl common-lisp el elisp emacs-lisp scheme scm rkt racket",
          .keywords = "and begin case catch cond declare defclass defconst defconstant defcustom define define-syntax defgeneric defmacro defmethod defparameter defstruct defun defvar delay do dolist dotimes else flet if "
                      "labels lambda let let* letrec letrec* loop macrolet multiple-value-bind or progn quote require return return-from set! setf setq syntax-rules unless unwind-protect use-package when while",
          .values = "nil t", .comments = ";", .long_comments = "#| |#", .quotes = "", .long_texts = one_quote, .characters = "#\\",
          .rules = dash_letters | colon_names | end_marks | nested_comments },
        { .names = "vb vbnet vbs vba visualbasic bas",
          .keywords = "addhandler addressof and andalso as byref byval call case catch class const continue declare default delegate dim do each else elseif end enum event exit finally for friend function get "
                      "gettype global goto handles if implements imports in inherits interface is isnot let lib like loop me mod module mustinherit mustoverride mybase myclass namespace new next not "
                      "notinheritable of on operator option optional or orelse overloads overridable overrides paramarray partial private property protected public raiseevent readonly redim removehandler "
                      "resume return select set shadows shared static step stop structure sub synclock then throw to try trycast typeof until using wend when while with withevents writeonly xor",
          .types = "boolean byte char date decimal double integer long object sbyte short single string uinteger ulong ushort variant", .values = "true false nothing", .comments = "' rem", .quotes = "\"",
          .rules = any_case | hash_lines | doubled_quotes },
        { .names = "pas pascal delphi dpr lpr",
          .keywords = "and array as asm begin break case class const constructor continue destructor div do downto else end except exit exports file finalization finally for function goto if implementation in inherited initialization "
                      "inline interface is label library mod not object of on operator or out override packed private procedure program property protected public published raise record repeat set shl shr then "
                      "threadvar to try type unit until uses var virtual while with xor",
          .types = "ansistring boolean byte cardinal char double extended int64 integer longint longword pchar pointer real shortint single smallint string tobject widestring word", .values = "true false nil",
          .comments = c_comment, .long_comments = "{ } (* *)", .quotes = "'", .rules = any_case | doubled_quotes },
        { .names = "nim nims nimble",
          .keywords = "addr and as asm bind block break case cast concept const continue converter defer discard distinct div do elif else end enum except export finally for from func if import in include "
                      "interface is isnot iterator let macro method mixin mod not notin object of or out proc ptr raise ref return shl shr static template try tuple type using var when while xor yield",
          .types = "array bool byte char cstring float float32 float64 int int8 int16 int32 int64 openArray seq set string uint uint8 uint16 uint32 uint64 void", .values = "true false nil result",
          .comments = "#", .long_comments = "#[ ]#", .long_texts = three_quotes, .rules = one_letter | big_types | nested_comments },
        { .names = "nix", .keywords = "assert else if in inherit let or rec then with import", .values = "true false null", .comments = "#", .long_comments = c_long_comment, .quotes = "", .long_texts = one_quote, .raw_texts = "'' ''",
          .rules = dash_letters | dollar_in_texts },
        { .names = "tex latex sty cls bib", .comments = "%", .quotes = "", .raw_texts = "$$ $$", .rules = slash_names },
        { .names = "vim vimscript vimrc nvim",
          .keywords = "abort augroup autocmd break call catch command continue else elseif endfor endfunction endif endtry endwhile execute finally for function if in let map nmap nnoremap inoremap vnoremap "
                      "noremap normal return set setlocal silent source syntax try unlet while",
          .comments = "\"", .quotes = "\" '" },
        { .names = "asm s nasm masm assembly llvm ll", .keywords = "byword byte dword oword ptr qword rel times tword word xmmword ymmword yword", .comments = "; # //", .long_comments = c_long_comment, .rules = first_names },
        { .names = "matlab octave",
          .keywords = "break case catch classdef continue else elseif end enumeration events for function global if methods otherwise parfor persistent properties return spmd switch try while",
          .values = "true false pi inf nan Inf NaN eps", .comments = "%", .long_comments = "%{ %}", .rules = doubled_quotes | only_calls },
        { .names = "fortran f90 f95 f03 f08 f77",
          .keywords = "allocatable allocate associate block call case class contains continue cycle deallocate dimension do elemental else elseif end enddo endif exit extends external function go goto if implicit import in inout intent "
                      "interface intrinsic kind module none nullify only operator optional out parameter pointer print private procedure program protected public pure read recursive result return save select stop "
                      "subroutine target then to type use value where while write",
          .types = "character complex integer logical real double precision", .comments = "!", .rules = any_case | doubled_quotes },
        { .names = "verilog systemverilog sv svh vh",
          .keywords = "always always_comb always_ff always_latch assert assign automatic begin case casex casez class default define disable else end endcase endclass endfunction endgenerate endinterface endmodule endpackage "
                      "endtask enum export extends extern final for foreach forever fork function generate if import include initial inout input interface join localparam modport module negedge new output package packed "
                      "parameter posedge repeat return struct task timescale typedef union unique virtual while",
          .types = "bit byte int integer logic longint real reg shortint signed string tri unsigned void wire", .comments = c_comment, .long_comments = c_long_comment, .quotes = "\"",
          .rules = dollar_names | raw_prefix },
        { .names = "vhdl vhd",
          .keywords = "after alias all and architecture array assert attribute begin body case component configuration constant downto else elsif end entity exit file for function generate generic if impure in inout is library loop map "
                      "mod nand next nor not null of on open or others out package port process pure range record report return select severity signal subtype then to type until use variable wait when while with xor",
          .types = "bit bit_vector boolean character integer natural positive real signed std_logic std_logic_vector string time unsigned", .values = "true false", .comments = "--", .long_comments = c_long_comment, .rules = any_case | one_letter },
        { .names = "ada adb ads",
          .keywords = "abort abs abstract accept access aliased all and array at begin body case constant declare delay delta digits do else elsif end entry exception exit for function generic goto if in interface is limited loop "
                      "mod new not null of or others out overriding package parallel pragma private procedure protected raise range record rem renames requeue return reverse select separate some subtype "
                      "synchronized tagged task terminate then type until use when while with xor",
          .types = "boolean character duration float integer long_float long_integer natural positive string", .values = "true false", .comments = "--", .rules = any_case | one_letter | doubled_quotes },
        { .names = "d di",
          .keywords = "abstract alias align asm assert auto body break case cast catch class const continue debug default delegate delete deprecated do else enum export extern final finally for foreach foreach_reverse function "
                      "goto if immutable import in inout interface invariant is lazy macro mixin module new nothrow out override package pragma private protected public pure ref return scope shared static struct super "
                      "switch synchronized template this throw try typeid typeof union unittest version while with",
          .types = "bool byte char dchar double float int long real short string ubyte uint ulong ushort void wchar", .values = "true false null", .comments = c_comment, .long_comments = "/* */ /+ +/",
          .raw_texts = "` `", .rules = one_letter | typed_names | at_names | big_types },
        { .names = "coffee coffeescript",
          .keywords = "and break by catch class continue delete do else extends finally for if in instanceof is isnt loop new not of or return super switch then this throw try typeof unless until when while yield",
          .values = "true false null undefined on off yes no", .comments = "#", .long_comments = "### ###", .long_texts = python_quotes, .rules = at_names | big_types | regular | hash_in_texts },
        { .names = "gd gdscript",
          .keywords = "and as assert await break breakpoint class class_name const continue elif else enum extends for func if in is match not or pass return self setget signal static super tool var when while yield",
          .types = "bool float int void", .values = "true false null PI TAU INF NAN", .comments = "#", .long_texts = three_quotes, .rules = at_names | dollar_names | big_types },
        { .names = "awk gawk mawk", .keywords = "BEGIN END break continue delete do else exit for func function getline if in next nextfile print printf return while", .comments = "#", .quotes = "\"", .rules = dollar_names | regular },
        { .names = "prisma", .keywords = "datasource enum generator model", .types = "BigInt Boolean Bytes DateTime Decimal Float Int Json String", .values = "true false", .comments = c_comment, .rules = at_names | big_types },
        { .names = "mermaid mmd",
          .keywords = "activate actor alt as class classDef classDiagram click critical deactivate direction else end erDiagram flowchart gantt gitGraph graph journey left link linkStyle loop mindmap note of opt over par "
                      "participant pie rect right section sequenceDiagram state stateDiagram style subgraph timeline title",
          .values = "BT LR RL TB TD", .comments = "%%", .quotes = "\"" },
        { .names = "dot gv graphviz", .keywords = "digraph edge graph node strict subgraph", .values = "true false", .comments = "// #", .long_comments = c_long_comment, .quotes = "\"" },
        { .names = "md markdown mdx mkd", .long_comments = "<!-- -->", .reader = e_reader::markdown },
        { .names = "diff patch udiff", .reader = e_reader::diff },
    };

    std::vector<t_language>& added() { // by an app
        static std::vector<t_language> all;
        return all;
    }

    // calls it with each word of a list, until it returns true
    template<class T>
    bool each(std::string_view list, T&& of) {
        while (!list.empty()) {
            const size_t end = smaller(list.find(' '), list.size());
            if (end > 0 && of(list.substr(0, end)))
                return true;
            list.remove_prefix(smaller(end + 1, list.size()));
        }
        return false;
    }

    constexpr std::string_view before_types = "class struct enum union interface trait impl protocol extension namespace module mod new extends implements type typename record object concept instanceof package contract "
                                              "service message", before_functions = "def fn func function fun sub proc macro defn defp defmacro defun define macro_rules";
    bool is_in(std::string_view list, std::string_view word) {
        return each(list, [&](std::string_view one) { return one == word; });
    }

    size_t hash_of_word(std::string_view word) {
        size_t out = word.size();
        for (const char c : word)
            out = (out ^ (unsigned char)c) * 0x9E3779B1u;
        return out ^ out >> 15;
    }

    char lower(char c) { return c >= 'A' && c <= 'Z' ? (char)(c + 32) : c; }

    struct t_any_case { // of its letters
        size_t operator()(std::string_view name) const {
            size_t out = name.size();
            for (const char c : name)
                out = (out ^ (unsigned char)lower(c)) * 0x9E3779B1u;
            return out ^ out >> 15;
        }
        bool operator()(std::string_view a, std::string_view b) const { return std::equal(a.begin(), a.end(), b.begin(), b.end(), [](char x, char y) { return lower(x) == lower(y); }); }
    };
    using t_names = std::unordered_map<std::string_view, int, t_any_case, t_any_case>; // the language that has it
    void take(t_names& all, std::string_view names, int language) {
        each(names, [&](std::string_view name) {
            all[name] = language;
            return false;
        });
    }
    t_names& names() {
        static t_names all;
        if (all.empty())
            for (int i = (int)std::size(known); i-- > 0; ) // the first one that has it
                take(all, known[i].names, i);
        return all;
    }

    void fill(t_words& to) {
        using enum t_words::e_letter;
        const t_language& of = to.of;
        for (int c = 0; c < 256; c++)
            to.letters[c] = c == ' ' || c == '\t' || c == '\r' ? blank : (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || c == '_' || c >= 0x80 ? letter : c >= '0' && c <= '9' ? digit : other;
        for (int c = 0; c < 256; c++)
            to.in_names[c] = to.letters[c] == letter || to.letters[c] == digit;
        to.in_names['$'] = (of.rules & dollar_letters) != 0;
        to.in_names['-'] = (of.rules & dash_letters) != 0;
        std::fill(std::begin(to.in_texts), std::end(to.in_texts), false);
        for (const char c : { '$', '#', '\\', '{', '%' })
            to.in_texts[(unsigned char)c] = true;
        for (const char c : { '(', '[', '{' })
            to.letters[(unsigned char)c] = opens;
        for (const char c : { ')', ']', '}' })
            to.letters[(unsigned char)c] = closes;
        const auto when = [&](unsigned long long rules, char c, t_words::e_letter is) {
            if (of.rules & rules)
                to.letters[(unsigned char)c] = is;
        };
        when(hash_lines | hash_attributes | hash_texts, '#', hash);
        when(at_names, '@', at);
        when(dollar_names, '$', dollar);
        when(dollar_letters, '$', letter);
        when(colon_names, ':', colon);
        when(slash_names | slash_lines, '\\', backslash);
        when(regular, '/', slash);
        when(tags | here_texts, '<', less);
        each(of.quotes, [&](std::string_view c) { to.letters[(unsigned char)c[0]] = quote; return false; });
        if (of.rules & code_in_texts)
            to.letters['`'] = quote;

        each(of.comments, [&](std::string_view begin) { to.comments.push_back(begin); return false; });
        const auto pairs = [](std::string_view list, bool raw, std::vector<t_words::t_pair>* out) {
            bool ends = false;
            each(list, [&](std::string_view word) {
                if (ends)
                    out->back().end = word;
                else
                    out->push_back({ word, {}, raw });
                ends = !ends;
                return false;
            });
        };
        pairs(of.long_comments, true, &to.long_comments);
        pairs(of.long_texts, false, &to.long_texts);
        pairs(of.raw_texts, true, &to.long_texts);
        std::fill(std::begin(to.may_begin), std::end(to.may_begin), false);
        const auto begins = [&](std::string_view with) {
            to.may_begin[(unsigned char)with[0]] = true;
            if (of.rules & any_case && with[0] >= 'a' && with[0] <= 'z')
                to.may_begin[with[0] - 32] = true;
        };
        for (const std::string_view with : to.comments)
            begins(with);
        for (const auto& pair : to.long_comments)
            begins(pair.begin);
        for (const auto& pair : to.long_texts)
            begins(pair.begin);
        to.may_begin['['] |= (of.rules & bracket_texts) != 0;
        if (!of.characters.empty())
            begins(of.characters);

        size_t count = 0;
        for (const std::string_view list : { of.keywords, of.types, of.values, of.names_too })
            count += std::count(list.begin(), list.end(), ' ') + 1;
        size_t size = 16;
        while (size < count * 2)
            size *= 2;
        to.table.assign(size, {});
        const auto put = [&](std::string_view list, e_kind kind, bool loose = false) {
            each(list, [&](std::string_view word) {
                size_t i = hash_of_word(word) & (size - 1);
                while (to.table[i].word)
                    i = (i + 1) & (size - 1);
                to.table[i] = { word.data(), (unsigned char)word.size(), kind, kind != e_kind::keyword ? e_kind::plain : is_in(before_types, word) ? e_kind::type : is_in(before_functions, word) && !(of.rules & only_calls) ? e_kind::function : e_kind::plain, loose };
                to.lengths[(unsigned char)word[0] & 127] |= 1u << (word.size() & 31);
                return false;
            });
        };
        put(of.keywords, e_kind::keyword);
        put(of.types, e_kind::type);
        put(of.values, e_kind::value);
        put(of.names_too, e_kind::keyword, true);
    }

    std::vector<std::unique_ptr<t_words>>& made() { // by the number of the language, the ones an app added come after ours
        static std::vector<std::unique_ptr<t_words>> all;
        return all;
    }
}

const t_words::t_entry* t_words::look_up(std::string_view word) const {
    if (word.empty() || (unsigned char)word[0] >= 128)
        return nullptr;
    char lowered[24];
    if (of.rules & any_case) {
        if (word.size() > sizeof(lowered))
            return nullptr;
        for (size_t i = 0; i < word.size(); i++)
            lowered[i] = lower(word[i]);
        word = { lowered, word.size() };
    }
    if (word.size() > 31 || !(lengths[(unsigned char)word[0]] & 1u << word.size()))
        return nullptr;
    for (size_t i = hash_of_word(word) & (table.size() - 1); table[i].word; i = (i + 1) & (table.size() - 1))
        if (table[i].length == word.size() && memcmp(table[i].word, word.data(), word.size()) == 0)
            return &table[i];
    return nullptr;
}

const t_words& celosia::code::words(int language) {
    auto& all = made();
    if ((size_t)language >= all.size())
        all.resize(language + 1);
    if (!all[language]) {
        all[language] = std::make_unique<t_words>();
        all[language]->of = language < (int)std::size(known) ? known[language] : added()[language - std::size(known)];
        fill(*all[language]);
    }
    return *all[language];
}

int celosia::code::add(const t_language& language) {
    const int number = (int)(std::size(known) + added().size());
    added().push_back(language);
    take(names(), language.names, number);
    return number;
}

int celosia::code::find(std::string_view name) {
    const auto look = [](std::string_view in, std::string_view ends) { // up to one of those
        const auto at = names().find(in.substr(0, in.find_first_of(ends)));
        return at != names().end() ? at->second : -1;
    };
    name.remove_prefix(smaller(name.find_first_not_of("{."), name.size())); // {.python .numberLines}, .bashrc
    int found = look(name, " \t,{}"); // cpp title="src/main.py"
    name.remove_prefix(name.find_last_of("/\\") + 1); // npos + 1 is 0
    if (found < 0)
        found = look(name, " \t,{}"); // My project/Makefile
    if (found < 0)
        found = look(name.substr(name.rfind('.') + 1), " \t,:;()[]{}\"'"); // main window.cpp:12
    return found;
}
