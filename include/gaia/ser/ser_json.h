#pragma once
#include "gaia/config/config.h"

#if GAIA_JSON_ENABLED

	#include <cmath>
	#include <cstdint>
	#include <cstdio>
	#include <cstdlib>
	#include <cstring>
	#include <limits>
	#include <type_traits>

	#include "gaia/cnt/darray.h"
	#include "gaia/core/utility.h"
	#include "gaia/ser/ser_buffer_binary.h"
	#include "gaia/util/str.h"

namespace gaia {
	namespace ser {
		//! Non-owning string view used by JSON APIs.
		using json_str_view = util::str_view;
		//! Owning string used by JSON APIs.
		using json_str = util::str;

		//! Options controlling semantic JSON output and fallback payloads.
		enum JsonSaveFlags : uint32_t {
			//! Disables optional snapshot and fallback payloads.
			None = 0,
			//! Includes a binary snapshot.
			BinarySnapshot = 1u << 0,
			//! Allows raw component data as a fallback.
			RawFallback = 1u << 1,
			//! Enables the standard snapshot and raw fallback behavior.
			Default = BinarySnapshot | RawFallback
		};

		//! Explicit presentation and import policy for runtime values in semantic JSON.
		//! Numeric enum and bitmask payloads are the default. Symbolic behavior must be requested.
		struct RuntimeJsonPolicy final {
			//! Emits enum constants by name and accepts named enum values during import.
			bool symbolicEnums = false;
			//! Emits bitmask values as arrays of flag names and accepts those arrays during import.
			bool symbolicBitmasks = false;
			//! Reports each reflected struct field a JSON object leaves out as a MissingField error.
			//! Off by default: an absent field keeps its current value.
			bool requireAllFields = false;
			//! Reports a value outside its field's authored minimum or maximum as a RangeViolation error and
			//! leaves the field unchanged. Off by default: only validated patches check ranges.
			bool enforceRanges = false;
		};

		//! Severity assigned to a JSON diagnostic.
		enum class JsonDiagSeverity : uint8_t {
			//! Informational message that does not indicate data loss.
			Info,
			//! Recoverable issue or adjusted input.
			Warning,
			//! Error that prevents faithful processing.
			Error
		};
		//! Machine-readable reason for a JSON diagnostic.
		enum class JsonDiagReason : uint8_t {
			//! No specific reason.
			None,
			//! Input contains an unrecognized field.
			UnknownField,
			//! Field location exceeds component storage.
			FieldOutOfBounds,
			//! Field value was adjusted while loading.
			FieldValueAdjusted,
			//! Payload supplied for a tag component was ignored.
			TagValueIgnored,
			//! Component payload is null.
			NullComponentPayload,
			//! Runtime fields and a raw fallback are both absent.
			MissingRuntimeFieldsOrRawPayload,
			//! Raw fallback cannot represent structure-of-arrays storage.
			SoaRawUnsupported,
			//! Component identifier is unknown.
			UnknownComponent,
			//! Operation does not support a tag component.
			TagComponentUnsupported,
			//! An entity name appears more than once.
			DuplicateEntityName,
			//! Component storage required by the payload is absent.
			MissingComponentStorage,
			//! Document omits the required archetypes section.
			MissingArchetypesSection,
			//! Document omits its format identifier.
			MissingFormatField,
			//! Document format version is not supported.
			UnsupportedFormatVersion,
			//! Input is not valid JSON.
			InvalidJson,
			//! Symbolic runtime constant is unknown.
			UnknownRuntimeConstant,
			//! Runtime constant is invalid in the current context.
			InvalidRuntimeConstant,
			//! JSON Pointer syntax or traversal path is invalid.
			InvalidPatchPath,
			//! Validated patch targets a read-only reflected field.
			ReadOnlyField,
			//! Validated patch targets a hidden reflected field.
			HiddenField,
			//! Patch value or selected endpoint is unsupported.
			UnsupportedPatchValue,
			//! Patch value violates an authored numeric range.
			RangeViolation,
			//! Patch was prepared against a stale schema manifest.
			StaleSchema,
			//! A reflected struct field is absent from the input.
			MissingField
		};

		//! One structured issue produced while reading or writing JSON.
		struct JsonDiagnostic {
			//! Diagnostic severity.
			JsonDiagSeverity severity = JsonDiagSeverity::Warning;
			//! Machine-readable reason.
			JsonDiagReason reason = JsonDiagReason::None;
			//! Path to the affected JSON value.
			json_str path;
			//! Human-readable explanation.
			json_str message;
		};

		//! Collection of JSON diagnostics with cached severity flags.
		struct JsonDiagnostics {
			//! Maximum path length read from a null-terminated string.
			static constexpr uint32_t MaxDiagPathLength = 1024;
			//! Maximum message length read from a null-terminated string.
			static constexpr uint32_t MaxDiagMessageLength = 2048;

			//! Recorded diagnostics in insertion order.
			cnt::darray<JsonDiagnostic> items;
			//! True when at least one warning has been added.
			bool hasWarnings = false;
			//! True when at least one error has been added.
			bool hasErrors = false;

			//! Appends a diagnostic.
			//! \param severity Diagnostic severity.
			//! \param reason Machine-readable reason.
			//! \param path Path to the affected value.
			//! \param message Human-readable explanation.
			void add(JsonDiagSeverity severity, JsonDiagReason reason, json_str_view path, json_str_view message) {
				JsonDiagnostic diag;
				diag.severity = severity;
				diag.reason = reason;
				diag.path.assign(path);
				diag.message.assign(message);
				items.push_back(diag);

				if (severity == JsonDiagSeverity::Warning)
					hasWarnings = true;
				else if (severity == JsonDiagSeverity::Error)
					hasErrors = true;
			}
			//! Appends a diagnostic with a null-terminated message.
			//! \param severity Diagnostic severity.
			//! \param reason Machine-readable reason.
			//! \param path Path to the affected value.
			//! \param message Null-terminated explanation.
			void add(JsonDiagSeverity severity, JsonDiagReason reason, json_str_view path, const char* message) {
				add(severity, reason, path, json_str_view(message, (uint32_t)GAIA_STRLEN(message, MaxDiagMessageLength)));
			}
			//! Appends a diagnostic from null-terminated strings.
			//! \param severity Diagnostic severity.
			//! \param reason Machine-readable reason.
			//! \param path Null-terminated path.
			//! \param message Null-terminated explanation.
			void add(JsonDiagSeverity severity, JsonDiagReason reason, const char* path, const char* message) {
				add(severity, reason, json_str_view(path, (uint32_t)GAIA_STRLEN(path, MaxDiagPathLength)),
						json_str_view(message, (uint32_t)GAIA_STRLEN(message, MaxDiagMessageLength)));
			}

			//! Checks whether warnings or errors were recorded.
			//! \return True when the collection contains an issue.
			GAIA_NODISCARD bool has_issues() const {
				return hasWarnings || hasErrors;
			}

			void clear() {
				items.clear();
				hasWarnings = false;
				hasErrors = false;
			}
		};

		//! Lightweight JSON serializer/deserializer.
		//! - write mode: emits JSON text into an internal string
		//! - read mode: parses JSON text from a provided input buffer
		//! It intentionally stays low-level and allocation-light (no DOM tree).
		class ser_json {
			static constexpr uint32_t MaxImplicitKeyLength = 384;
			static constexpr uint32_t MaxImplicitStringLength = 16u * 1024u * 1024u;
			static constexpr uint32_t MaxLiteralLength = 256u;
			//! Longest number token parse_number accepts, including the terminating null.
			static constexpr uint32_t MaxNumberLength = 128u;
			//! Maximum nested container depth accepted by skip_value().
			static constexpr uint32_t MaxSkipDepth = 256u;

			enum class CtxType : uint8_t { Object, Array };

			struct Ctx {
				CtxType type = CtxType::Object;
				bool first = true;
				bool needsValue = false;
			};

			json_str m_out;
			json_str m_parseScratch;
			cnt::darray<Ctx> m_ctx;
			const char* m_it = nullptr;
			const char* m_end = nullptr;

			GAIA_NODISCARD static bool parse_hex_quad(const char* str, uint32_t& value) {
				value = 0;
				GAIA_FOR(4) {
					const char ch = str[i];
					uint32_t digit = 0;
					if (ch >= '0' && ch <= '9')
						digit = (uint32_t)(ch - '0');
					else if (ch >= 'a' && ch <= 'f')
						digit = (uint32_t)(ch - 'a') + 10;
					else if (ch >= 'A' && ch <= 'F')
						digit = (uint32_t)(ch - 'A') + 10;
					else
						return false;
					value = (value << 4U) | digit;
				}
				return true;
			}

			static void append_utf8(json_str& out, uint32_t codePoint) {
				if (codePoint <= 0x7fU) {
					out.append((char)codePoint);
				} else if (codePoint <= 0x7ffU) {
					out.append((char)(0xc0U | (codePoint >> 6U)));
					out.append((char)(0x80U | (codePoint & 0x3fU)));
				} else if (codePoint <= 0xffffU) {
					out.append((char)(0xe0U | (codePoint >> 12U)));
					out.append((char)(0x80U | ((codePoint >> 6U) & 0x3fU)));
					out.append((char)(0x80U | (codePoint & 0x3fU)));
				} else {
					out.append((char)(0xf0U | (codePoint >> 18U)));
					out.append((char)(0x80U | ((codePoint >> 12U) & 0x3fU)));
					out.append((char)(0x80U | ((codePoint >> 6U) & 0x3fU)));
					out.append((char)(0x80U | (codePoint & 0x3fU)));
				}
			}

			static void add_escaped(json_str& out, const char* str, uint32_t len) {
				constexpr char HexDigits[] = "0123456789abcdef";
				out.reserve(out.size() + len);
				uint32_t runStart = 0;
				GAIA_FOR(len) {
					const unsigned char uch = (unsigned char)str[i];
					if (uch >= 0x20U && uch != '"' && uch != '\\')
						continue;

					if (i > runStart)
						out.append(str + runStart, i - runStart);

					switch (uch) {
						case '"':
							out.append("\\\"", 2U);
							break;
						case '\\':
							out.append("\\\\", 2U);
							break;
						case '\b':
							out.append("\\b", 2U);
							break;
						case '\f':
							out.append("\\f", 2U);
							break;
						case '\n':
							out.append("\\n", 2U);
							break;
						case '\r':
							out.append("\\r", 2U);
							break;
						case '\t':
							out.append("\\t", 2U);
							break;
						default: {
							const char esc[6] = {'\\', 'u', '0', '0', HexDigits[(uch >> 4U) & 0x0fU], HexDigits[uch & 0x0fU]};
							out.append(esc, 6U);
							break;
						}
					}
					runStart = i + 1U;
				}
				if (len > runStart)
					out.append(str + runStart, len - runStart);
			}

			void before_value() {
				if (m_ctx.empty())
					return;

				auto& ctx = m_ctx.back();
				if (ctx.type == CtxType::Array) {
					if (!ctx.first)
						m_out.append(",");
					ctx.first = false;
				} else {
					GAIA_ASSERT(ctx.needsValue);
					ctx.needsValue = false;
				}
			}

			//! Validates an RFC 8259 number token starting at m_it without advancing it.
			//! \return Validated token length in bytes, or 0 when the token is empty, too long, or invalid.
			// Keep forced inline so GCC does not outline the scanner across parse_number and skip_number.
			GAIA_NODISCARD GAIA_FORCEINLINE uint32_t scan_number_token() const {
				if (m_it == nullptr || m_end == nullptr || m_it >= m_end)
					return 0;

				uint32_t len = 0;
				while (m_it + len < m_end) {
					const char ch = m_it[len];
					if (ch == ' ' || ch == '\t' || ch == '\n' || ch == '\r' || ch == ',' || ch == ']' || ch == '}')
						break;
					if (++len >= MaxNumberLength)
						return 0;
				}
				if (len == 0)
					return 0;

				// Enforce RFC 8259 number syntax so non-JSON forms (hex, nan, inf, +1, .5) fail.
				uint32_t pos = 0;
				if (m_it[pos] == '-')
					++pos;
				if (pos >= len)
					return 0;
				if (m_it[pos] == '0') {
					++pos;
					if (pos < len && m_it[pos] >= '0' && m_it[pos] <= '9')
						return 0;
				} else if (m_it[pos] >= '1' && m_it[pos] <= '9') {
					while (pos < len && m_it[pos] >= '0' && m_it[pos] <= '9')
						++pos;
				} else {
					return 0;
				}
				if (pos < len && m_it[pos] == '.') {
					++pos;
					if (pos >= len || m_it[pos] < '0' || m_it[pos] > '9')
						return 0;
					while (pos < len && m_it[pos] >= '0' && m_it[pos] <= '9')
						++pos;
				}
				if (pos < len && (m_it[pos] == 'e' || m_it[pos] == 'E')) {
					++pos;
					if (pos < len && (m_it[pos] == '+' || m_it[pos] == '-'))
						++pos;
					if (pos >= len || m_it[pos] < '0' || m_it[pos] > '9')
						return 0;
					while (pos < len && m_it[pos] >= '0' && m_it[pos] <= '9')
						++pos;
				}
				return pos == len ? len : 0;
			}

		public:
			ser_json() = default;

			//! \param json Input buffer. It must outlive parsing.
			//! \param len Input length in bytes.
			ser_json(const char* json, uint32_t len) {
				reset_input(json, len);
			}
			//! Creates a reader over a null-terminated character array.
			//! \tparam N Array extent including the terminator.
			//! \param json Input character array. It must outlive parsing.
			template <size_t N>
			explicit ser_json(const char (&json)[N]) {
				static_assert(N > 0);
				reset_input(json, (uint32_t)(N - 1));
			}

			//! Sets an input JSON buffer for parsing.
			//! \param json Input buffer. It must outlive parsing, or null to clear input.
			//! \param len Input length in bytes.
			void reset_input(const char* json, uint32_t len) {
				if (json == nullptr) {
					m_it = nullptr;
					m_end = nullptr;
					return;
				}

				m_it = json;
				m_end = json + len;
			}
			//! Sets input from a null-terminated character array.
			//! \tparam N Array extent including the terminator.
			//! \param json Input character array. It must outlive parsing.
			template <size_t N>
			void reset_input(const char (&json)[N]) {
				static_assert(N > 0);
				reset_input(json, (uint32_t)(N - 1));
			}

			//! Clears output JSON text and writer context.
			void clear() {
				m_out.clear();
				m_parseScratch.clear();
				m_ctx.clear();
			}

			//! Returns currently emitted output text.
			//! \return Reference to the owned output string.
			GAIA_NODISCARD const json_str& str() const {
				return m_out;
			}

			//! Returns true if parser has reached end of input.
			//! \return True when no unread input remains.
			GAIA_NODISCARD bool eof() const {
				return m_it == nullptr || m_end == nullptr || m_it >= m_end;
			}

			//! Returns next non-consumed character.
			//! \return Next input character.
			GAIA_NODISCARD char peek() const {
				GAIA_ASSERT(m_it != nullptr && m_it < m_end);
				return *m_it;
			}

			//! Skips whitespace in parser input.
			void ws() {
				if (m_it == nullptr || m_end == nullptr)
					return;
				while (m_it < m_end) {
					const char c = *m_it;
					if (c != ' ' && c != '\t' && c != '\n' && c != '\r')
						break;
					++m_it;
				}
			}

			GAIA_NODISCARD const char* pos() const {
				return m_it;
			}

			GAIA_NODISCARD const char* end() const {
				return m_end;
			}

			void begin_object() {
				before_value();
				m_out.append("{");
				m_ctx.push_back({CtxType::Object, true, false});
			}

			void end_object() {
				GAIA_ASSERT(!m_ctx.empty() && m_ctx.back().type == CtxType::Object);
				m_ctx.pop_back();
				m_out.append("}");
			}

			void begin_array() {
				before_value();
				m_out.append("[");
				m_ctx.push_back({CtxType::Array, true, false});
			}

			void end_array() {
				GAIA_ASSERT(!m_ctx.empty() && m_ctx.back().type == CtxType::Array);
				m_ctx.pop_back();
				m_out.append("]");
			}

			//! Writes an object member key from a buffer with explicit length \a len.
			void key(const char* name, uint32_t len) {
				GAIA_ASSERT(name != nullptr || len == 0);
				GAIA_ASSERT(!m_ctx.empty() && m_ctx.back().type == CtxType::Object);
				auto& ctx = m_ctx.back();
				GAIA_ASSERT(!ctx.needsValue);

				if (!ctx.first)
					m_out.append(",");
				ctx.first = false;
				ctx.needsValue = true;

				m_out.append("\"");
				if (len > 0 && name != nullptr)
					add_escaped(m_out, name, len);
				m_out.append("\":");
			}

			//! Writes an object member key from a null-terminated string.
			void key(const char* name) {
				GAIA_ASSERT(name != nullptr);
				key(name, (uint32_t)GAIA_STRLEN(name, MaxImplicitKeyLength));
			}

			//! Writes an object member key from a string view.
			void key(json_str_view name) {
				key(name.data(), (uint32_t)name.size());
			}

			void value_null() {
				before_value();
				m_out.append("null");
			}

			void value_bool(bool v) {
				before_value();
				if (v)
					m_out.append("true");
				else
					m_out.append("false");
			}

			template <typename TInt, typename = std::enable_if_t<std::is_integral_v<TInt> && !std::is_same_v<TInt, bool>>>
			void value_int(TInt v) {
				before_value();

				char buff[32];
				char* pEnd = buff + sizeof(buff);
				char* pCur = pEnd;

				uint64_t mag = 0;
				bool neg = false;
				if constexpr (std::is_signed_v<TInt>) {
					const int64_t sv = (int64_t)v;
					if (sv < 0) {
						neg = true;
						mag = (uint64_t)0 - (uint64_t)sv;
					} else {
						mag = (uint64_t)sv;
					}
				} else {
					mag = (uint64_t)v;
				}

				do {
					*--pCur = (char)('0' + (mag % 10U));
					mag /= 10U;
				} while (mag != 0U);

				if (neg)
					*--pCur = '-';

				m_out.append(pCur, (uint32_t)(pEnd - pCur));
			}

			//! Writes a JSON array of unsigned byte values `[b0,b1,...]` without per-byte formatting overhead.
			//! \param pData Byte buffer to serialize. May be nullptr when \a len is zero.
			//! \param len Number of bytes to serialize.
			void value_byte_array(const uint8_t* pData, uint32_t len) {
				GAIA_ASSERT(pData != nullptr || len == 0);
				before_value();

				if (len == 0) {
					m_out.append("[]", 2U);
					return;
				}

				m_out.reserve(m_out.size() + 2U + len * 4U);
				char chunk[512];
				uint32_t pos = 0;
				chunk[pos++] = '[';
				GAIA_FOR(len) {
					if (pos > (uint32_t)(sizeof(chunk) - 5U)) {
						m_out.append(chunk, pos);
						pos = 0;
					}
					if (i != 0U)
						chunk[pos++] = ',';
					const uint32_t b = pData[i];
					if (b >= 100U) {
						chunk[pos++] = (char)('0' + (b / 100U));
						chunk[pos++] = (char)('0' + ((b / 10U) % 10U));
						chunk[pos++] = (char)('0' + (b % 10U));
					} else if (b >= 10U) {
						chunk[pos++] = (char)('0' + (b / 10U));
						chunk[pos++] = (char)('0' + (b % 10U));
					} else {
						chunk[pos++] = (char)('0' + b);
					}
				}
				chunk[pos++] = ']';
				m_out.append(chunk, pos);
			}

			void value_float(float v) {
				if (!std::isfinite(v)) {
					value_null();
					return;
				}
				before_value();
				char buff[64];
				(void)GAIA_STRFMT(buff, sizeof(buff), "%.9g", (double)v);
				m_out.append(buff, (uint32_t)GAIA_STRLEN(buff, (size_t)sizeof(buff)));
			}

			void value_float(double v) {
				if (!std::isfinite(v)) {
					value_null();
					return;
				}
				before_value();
				char buff[64];
				(void)GAIA_STRFMT(buff, sizeof(buff), "%.17g", v);
				m_out.append(buff, (uint32_t)GAIA_STRLEN(buff, (size_t)sizeof(buff)));
			}

			//! Writes a JSON string value from a buffer with explicit length \a len.
			void value_string(const char* str, uint32_t len) {
				GAIA_ASSERT(str != nullptr || len == 0);
				before_value();
				m_out.append("\"");
				if (len > 0 && str != nullptr)
					add_escaped(m_out, str, len);
				m_out.append("\"");
			}

			//! Writes a JSON string value from a null-terminated string.
			void value_string(const char* str) {
				GAIA_ASSERT(str != nullptr);
				value_string(str, (uint32_t)GAIA_STRLEN(str, MaxImplicitStringLength));
			}

			//! Writes a JSON string value from a string view.
			void value_string(json_str_view str) {
				value_string(str.data(), (uint32_t)str.size());
			}

			bool consume(char ch) {
				ws();
				if (m_it == nullptr || m_end == nullptr || m_it >= m_end || *m_it != ch)
					return false;
				++m_it;
				return true;
			}

			bool expect(char ch) {
				return consume(ch);
			}

			//! Opens a JSON object ('{') or array ('[') and reports whether it is non-empty.
			//! \param open Opening delimiter ('{' or '[').
			//! \param[out] more Set to true when at least one element follows, false when the container closed immediately.
			//! \return False when the opening delimiter is missing.
			// Keep forced inline so GCC does not outline tight container parser loops.
			GAIA_FORCEINLINE bool parse_open(char open, bool& more) {
				GAIA_ASSERT(open == '{' || open == '[');
				if (!expect(open))
					return false;
				const char close = open == '{' ? '}' : ']';
				more = !consume(close);
				return true;
			}

			//! Advances past a comma or closing delimiter inside a JSON object or array.
			//! Trailing commas are rejected because consuming ',' sets \a more without accepting \a close.
			//! \param close Closing delimiter ('}' or ']').
			//! \param[out] more Set to true when another element follows, false when \a close was consumed.
			//! \return False when neither ',' nor \a close is present.
			// Keep forced inline so GCC does not outline tight container parser loops.
			GAIA_FORCEINLINE bool parse_next(char close, bool& more) {
				if (consume(',')) {
					more = true;
					return true;
				}
				if (consume(close)) {
					more = false;
					return true;
				}
				return false;
			}

			//! Parses an object member key followed by ':', pinning escaped text into \a pin so \a key survives nested reads.
			//! \param[out] key Receives the decoded key view.
			//! \param[out] pin Owns unescaped text when the key contained escape sequences.
			//! \param[out] fromScratch Optional flag receiving whether the key required unescaping.
			//! \return False when the key string or ':' separator is missing or invalid.
			bool parse_key(json_str_view& key, json_str& pin, bool* fromScratch = nullptr) {
				bool escaped = false;
				if (!parse_string_view(key, &escaped))
					return false;
				if (escaped) {
					pin.assign(key.data(), key.size());
					key = pin;
				}
				if (fromScratch != nullptr)
					*fromScratch = escaped;
				return expect(':');
			}

			bool parse_literal(const char* lit) {
				ws();
				if (m_it == nullptr || m_end == nullptr || lit == nullptr)
					return false;

				const auto litLen = (uint32_t)GAIA_STRLEN(lit, MaxLiteralLength);
				if (litLen >= MaxLiteralLength)
					return false;
				if ((uint32_t)(m_end - m_it) < litLen)
					return false;
				if (memcmp(m_it, lit, litLen) != 0)
					return false;
				m_it += litLen;
				return true;
			}

			bool parse_string_view(json_str_view& out, bool* fromScratch = nullptr) {
				ws();
				if (m_it == nullptr || m_end == nullptr || m_it >= m_end || *m_it != '"')
					return false;

				++m_it;
				const char* begin = m_it;
				bool escaped = false;
				bool closed = false;
				m_parseScratch.clear();
				while (m_it < m_end) {
					const char ch = *m_it++;
					if (ch == '"') {
						closed = true;
						break;
					}
					// RFC 8259 forbids unescaped control characters (U+0000..U+001F) in strings.
					if ((unsigned char)ch < 0x20U)
						return false;

					if (ch == '\\') {
						if (!escaped) {
							escaped = true;
							const auto prefixLen = (size_t)((m_it - 1) - begin);
							if (prefixLen > 0)
								m_parseScratch.append(begin, (uint32_t)prefixLen);
						}

						if (m_it >= m_end)
							return false;
						const char esc = *m_it++;
						switch (esc) {
							case '"':
							case '\\':
							case '/':
								m_parseScratch.append(esc);
								break;
							case 'b':
								m_parseScratch.append('\b');
								break;
							case 'f':
								m_parseScratch.append('\f');
								break;
							case 'n':
								m_parseScratch.append('\n');
								break;
							case 'r':
								m_parseScratch.append('\r');
								break;
							case 't':
								m_parseScratch.append('\t');
								break;
							case 'u': {
								if ((uint32_t)(m_end - m_it) < 4)
									return false;
								uint32_t codePoint = 0;
								if (!parse_hex_quad(m_it, codePoint))
									return false;
								m_it += 4;
								if (codePoint >= 0xd800U && codePoint <= 0xdbffU) {
									if ((uint32_t)(m_end - m_it) < 6 || m_it[0] != '\\' || m_it[1] != 'u')
										return false;
									uint32_t low = 0;
									if (!parse_hex_quad(m_it + 2, low) || low < 0xdc00U || low > 0xdfffU)
										return false;
									m_it += 6;
									codePoint = 0x10000U + ((codePoint - 0xd800U) << 10U) + (low - 0xdc00U);
								} else if (codePoint >= 0xdc00U && codePoint <= 0xdfffU) {
									return false;
								}
								append_utf8(m_parseScratch, codePoint);
								break;
							}
							default:
								return false;
						}
					} else if (escaped)
						m_parseScratch.append(ch);
				}

				if (!closed || m_it > m_end)
					return false;

				if (escaped) {
					if (fromScratch != nullptr)
						*fromScratch = true;
					out = m_parseScratch.view();
				} else {
					if (fromScratch != nullptr)
						*fromScratch = false;
					out = json_str_view(begin, (uint32_t)((m_it - 1) - begin));
				}
				return true;
			}

			bool parse_string(json_str& out) {
				json_str_view view;
				if (!parse_string_view(view))
					return false;
				out.assign(view);
				return true;
			}

			bool parse_string_eq(const char* literal) {
				json_str_view view;
				if (!parse_string_view(view))
					return false;
				const auto literalLen = (size_t)GAIA_STRLEN(literal, MaxLiteralLength);
				if (literalLen >= MaxLiteralLength)
					return false;
				return view.size() == literalLen && memcmp(view.data(), literal, literalLen) == 0;
			}

			//! Scans an integer JSON token without converting through floating point.
			//! Integral exponents are folded into the magnitude. Decimal tokens are reported through \a integerToken as
			//! non-integers and are not consumed.
			//! \param negative Receives whether the token has a leading minus sign.
			//! \param magnitude Receives the unsigned magnitude, saturated to UINT64_MAX on overflow.
			//! \param overflow Receives whether the magnitude exceeds UINT64_MAX.
			//! \param adjusted Receives whether a negative exponent discarded non-zero fractional digits.
			//! \param integerToken Receives whether the token represents an integer without a decimal point.
			//! \return False when the input does not begin with a numeric token.
			bool
			parse_integer_token(bool& negative, uint64_t& magnitude, bool& overflow, bool& adjusted, bool& integerToken) {
				ws();
				negative = false;
				magnitude = 0;
				overflow = false;
				adjusted = false;
				integerToken = false;
				if (m_it == nullptr || m_end == nullptr || m_it >= m_end)
					return false;

				const char* p = m_it;
				if (*p == '-') {
					negative = true;
					++p;
				}
				if (p >= m_end || *p < '0' || *p > '9')
					return false;
				const char* digitsBegin = p;
				if (*p == '0' && p + 1 < m_end && p[1] >= '0' && p[1] <= '9')
					return false;

				constexpr uint64_t MaxValue = (std::numeric_limits<uint64_t>::max)();
				while (p < m_end && *p >= '0' && *p <= '9') {
					const auto digit = (uint64_t)(*p - '0');
					if (magnitude > (MaxValue - digit) / 10)
						overflow = true;
					else if (!overflow)
						magnitude = magnitude * 10 + digit;
					++p;
				}
				const char* digitsEnd = p;

				if (p < m_end && *p == '.') {
					const char* decimalIt = p + 1;
					if (decimalIt >= m_end || *decimalIt < '0' || *decimalIt > '9')
						return false;
					while (decimalIt < m_end && *decimalIt >= '0' && *decimalIt <= '9')
						++decimalIt;
					if (decimalIt < m_end && (*decimalIt == 'e' || *decimalIt == 'E')) {
						++decimalIt;
						if (decimalIt < m_end && (*decimalIt == '+' || *decimalIt == '-'))
							++decimalIt;
						if (decimalIt >= m_end || *decimalIt < '0' || *decimalIt > '9')
							return false;
					}
					return true;
				}
				if (p < m_end && (*p == 'e' || *p == 'E')) {
					const char* exponentIt = p + 1;
					bool negativeExponent = false;
					if (exponentIt < m_end && (*exponentIt == '+' || *exponentIt == '-')) {
						negativeExponent = *exponentIt == '-';
						++exponentIt;
					}
					if (exponentIt >= m_end || *exponentIt < '0' || *exponentIt > '9')
						return false;

					uint32_t exponent = 0;
					bool exponentOverflow = false;
					while (exponentIt < m_end && *exponentIt >= '0' && *exponentIt <= '9') {
						const auto digit = (uint32_t)(*exponentIt - '0');
						if (exponent > (UINT32_MAX - digit) / 10)
							exponentOverflow = true;
						else if (!exponentOverflow)
							exponent = exponent * 10 + digit;
						++exponentIt;
					}

					if (negativeExponent && (exponentOverflow || exponent != 0)) {
						const auto digitCount = (uint32_t)(digitsEnd - digitsBegin);
						const auto keptCount = exponentOverflow || exponent >= digitCount ? 0U : digitCount - exponent;
						magnitude = 0;
						overflow = false;
						for (uint32_t i = 0; i < keptCount; ++i) {
							const auto digit = (uint64_t)(digitsBegin[i] - '0');
							if (magnitude > (MaxValue - digit) / 10)
								overflow = true;
							else if (!overflow)
								magnitude = magnitude * 10 + digit;
						}
						for (uint32_t i = keptCount; i < digitCount; ++i)
							adjusted = adjusted || digitsBegin[i] != '0';
					} else if (exponentOverflow || exponent > 19) {
						overflow = magnitude != 0;
					} else {
						while (exponent-- > 0) {
							if (magnitude > MaxValue / 10) {
								overflow = true;
								break;
							}
							magnitude *= 10;
						}
					}
					p = exponentIt;
				}

				if (overflow)
					magnitude = MaxValue;

				integerToken = true;
				m_it = p;
				return true;
			}

			//! Parses a number token that ends within the input.
			//! The token runs up to the next whitespace, ',', ']' or '}' or the end of the input, and the whole token
			//! must be a number. Bytes past the input length are never read, so the input need not be null-terminated.
			//! \param value Receives the parsed number.
			//! \return False when the token is empty, longer than 127 bytes, or not a whole number.
			bool parse_number(double& value) {
				ws();
				const uint32_t len = scan_number_token();
				if (len == 0)
					return false;

				// std::strtod reads until a byte that cannot continue the number and ignores m_end. Copy the token
				// into a null-terminated buffer so it stops where the input does.
				char token[MaxNumberLength];
				memcpy(token, m_it, len);
				token[len] = 0;

				char* pEnd = nullptr;
				const double parsed = std::strtod(token, &pEnd);
				if (pEnd != token + len)
					return false;

				value = parsed;
				m_it += len;
				return true;
			}

			//! Validates and skips a JSON number token without invoking floating-point conversion.
			//! \return True when a syntactically valid RFC 8259 number was consumed.
			bool skip_number() {
				ws();
				const uint32_t len = scan_number_token();
				if (len == 0)
					return false;

				m_it += len;
				return true;
			}

			//! Parses a JSON integer byte in `[0, 255]`, using a direct decimal fast path and falling back to
			//! `parse_number()` for fractional or exponential representations.
			//! \param value Receives the parsed byte value.
			//! \return True when a valid integer value in `[0, 255]` was consumed.
			bool parse_byte(uint8_t& value) {
				ws();
				if (m_it == nullptr || m_end == nullptr || m_it >= m_end)
					return false;

				const char first = *m_it;
				if (first >= '0' && first <= '9') {
					const char* p = m_it;
					uint32_t v = (uint32_t)(*p++ - '0');
					if (first == '0') {
						if (p < m_end && *p >= '0' && *p <= '9')
							return false;
					} else {
						while (p < m_end && *p >= '0' && *p <= '9') {
							v = v * 10U + (uint32_t)(*p++ - '0');
							if (v > 255U)
								return false;
						}
					}
					if (p == m_end || *p == ',' || *p == ']' || *p == '}' || *p == ' ' || *p == '\t' || *p == '\n' ||
							*p == '\r') {
						value = (uint8_t)v;
						m_it = p;
						return true;
					}
					if (*p != '.' && *p != 'e' && *p != 'E')
						return false;
				}

				double d = 0.0;
				if (!parse_number(d))
					return false;
				if (!std::isfinite(d) || d < 0.0 || d > 255.0)
					return false;
				const auto v = (uint32_t)d;
				if ((double)v != d)
					return false;
				value = (uint8_t)v;
				return true;
			}

			bool parse_bool(bool& value) {
				if (parse_literal("true")) {
					value = true;
					return true;
				}
				if (parse_literal("false")) {
					value = false;
					return true;
				}
				return false;
			}

			bool parse_null() {
				return parse_literal("null");
			}

			bool skip_value(uint32_t depth = 0) {
				if (depth >= MaxSkipDepth)
					return false;

				ws();
				if (m_it == nullptr || m_end == nullptr || m_it >= m_end)
					return false;

				if (*m_it == '{') {
					bool more = false;
					if (!parse_open('{', more))
						return false;

					while (more) {
						json_str_view key;
						if (!parse_string_view(key) || !expect(':') || !skip_value(depth + 1U))
							return false;
						if (!parse_next('}', more))
							return false;
					}
					return true;
				}

				if (*m_it == '[') {
					bool more = false;
					if (!parse_open('[', more))
						return false;

					while (more) {
						if (!skip_value(depth + 1U) || !parse_next(']', more))
							return false;
					}
					return true;
				}

				if (*m_it == '"') {
					json_str_view tmp;
					return parse_string_view(tmp);
				}

				if (*m_it == 't' || *m_it == 'f') {
					bool v = false;
					return parse_bool(v);
				}

				if (*m_it == 'n')
					return parse_null();

				return skip_number();
			}
		};

		namespace detail {
			//! \cond INTERNAL
			template <typename T>
			inline void copy_field_bytes(uint8_t* pFieldData, uint32_t size, const T& v) {
				memcpy(pFieldData, &v, size < sizeof(v) ? size : (uint32_t)sizeof(v));
			}

			template <typename TInt>
			inline bool read_runtime_field_json_int(ser_json& reader, uint8_t* pFieldData, uint32_t size, bool& ok) {
				if (pFieldData == nullptr || size != sizeof(TInt)) {
					ok = false;
					return false;
				}

				bool negative = false;
				uint64_t magnitude = 0;
				bool overflow = false;
				bool adjusted = false;
				bool integerToken = false;
				if (!reader.parse_integer_token(negative, magnitude, overflow, adjusted, integerToken))
					return false;

				if (integerToken) {
					if (adjusted)
						ok = false;
					TInt value = 0;
					if constexpr (std::is_signed_v<TInt>) {
						constexpr auto MaxPositive = (uint64_t)(std::numeric_limits<TInt>::max)();
						constexpr auto MaxNegative = MaxPositive + 1;
						if (negative) {
							if (overflow || magnitude > MaxNegative) {
								value = (std::numeric_limits<TInt>::lowest)();
								ok = false;
							} else if (magnitude == MaxNegative) {
								value = (std::numeric_limits<TInt>::lowest)();
							} else {
								value = (TInt) - (int64_t)magnitude;
							}
						} else if (overflow || magnitude > MaxPositive) {
							value = (std::numeric_limits<TInt>::max)();
							ok = false;
						} else {
							value = (TInt)magnitude;
						}
					} else {
						constexpr auto MaxValue = (uint64_t)(std::numeric_limits<TInt>::max)();
						if (negative) {
							if (overflow || magnitude != 0)
								ok = false;
						} else if (overflow || magnitude > MaxValue) {
							value = (std::numeric_limits<TInt>::max)();
							ok = false;
						} else {
							value = (TInt)magnitude;
						}
					}

					copy_field_bytes(pFieldData, size, value);
					return true;
				}

				double d = 0.0;
				if (!reader.parse_number(d))
					return false;

				if (!std::isfinite(d)) {
					ok = false;
					const TInt v = 0;
					copy_field_bytes(pFieldData, size, v);
					return true;
				}

				double clamped = std::trunc(d);
				if (clamped != d)
					ok = false;

				constexpr auto minVal = (double)(std::numeric_limits<TInt>::lowest)();
				constexpr auto maxVal = (double)(std::numeric_limits<TInt>::max)();
				if (clamped < minVal) {
					clamped = minVal;
					ok = false;
				} else if constexpr (sizeof(TInt) == sizeof(uint64_t)) {
					if (clamped >= maxVal) {
						const TInt v = (std::numeric_limits<TInt>::max)();
						copy_field_bytes(pFieldData, size, v);
						ok = false;
						return true;
					}
				} else if (clamped > maxVal) {
					clamped = maxVal;
					ok = false;
				}

				const TInt v = (TInt)clamped;
				copy_field_bytes(pFieldData, size, v);
				return true;
			}

			template <typename TFloat>
			inline bool read_runtime_field_json_float(ser_json& reader, uint8_t* pFieldData, uint32_t size, bool& ok) {
				if (pFieldData == nullptr || size != sizeof(TFloat)) {
					ok = false;
					return false;
				}

				double d = 0.0;
				if (!reader.parse_number(d))
					return false;

				if (!std::isfinite(d)) {
					ok = false;
					const TFloat v = (TFloat)0;
					copy_field_bytes(pFieldData, size, v);
					return true;
				}

				if constexpr (sizeof(TFloat) < sizeof(double)) {
					if (d < (double)(std::numeric_limits<TFloat>::lowest)() || d > (double)(std::numeric_limits<TFloat>::max)()) {
						ok = false;
						const TFloat v = (TFloat)0;
						copy_field_bytes(pFieldData, size, v);
						return true;
					}
				}

				const TFloat v = (TFloat)d;
				copy_field_bytes(pFieldData, size, v);
				return true;
			}

			template <typename T, typename WriteFn>
			inline bool
			write_runtime_typed_field_json(ser_json& writer, const uint8_t* pFieldData, uint32_t size, WriteFn&& writeFn) {
				if (pFieldData == nullptr || size != sizeof(T)) {
					writer.value_null();
					return false;
				}

				T v{};
				memcpy(&v, pFieldData, sizeof(T));
				writeFn(writer, v);
				return true;
			}

			inline bool
			write_runtime_field_json(ser_json& writer, const uint8_t* pFieldData, serialization_type_id type, uint32_t size) {
				auto writeInt = [](ser_json& dst, auto v) {
					dst.value_int(v);
				};
				auto writeFloat = [](ser_json& dst, auto v) {
					dst.value_float(v);
				};
				auto writeBool = [](ser_json& dst, bool v) {
					dst.value_bool(v);
				};

				switch (type) {
					case serialization_type_id::s8:
						return write_runtime_typed_field_json<int8_t>(writer, pFieldData, size, writeInt);
					case serialization_type_id::u8:
						return write_runtime_typed_field_json<uint8_t>(writer, pFieldData, size, writeInt);
					case serialization_type_id::s16:
						return write_runtime_typed_field_json<int16_t>(writer, pFieldData, size, writeInt);
					case serialization_type_id::u16:
						return write_runtime_typed_field_json<uint16_t>(writer, pFieldData, size, writeInt);
					case serialization_type_id::s32:
						return write_runtime_typed_field_json<int32_t>(writer, pFieldData, size, writeInt);
					case serialization_type_id::u32:
						return write_runtime_typed_field_json<uint32_t>(writer, pFieldData, size, writeInt);
					case serialization_type_id::s64:
						return write_runtime_typed_field_json<int64_t>(writer, pFieldData, size, writeInt);
					case serialization_type_id::u64:
						return write_runtime_typed_field_json<uint64_t>(writer, pFieldData, size, writeInt);
					case serialization_type_id::b:
						return write_runtime_typed_field_json<bool>(writer, pFieldData, size, writeBool);
					case serialization_type_id::f32:
						return write_runtime_typed_field_json<float>(writer, pFieldData, size, writeFloat);
					case serialization_type_id::f64:
						return write_runtime_typed_field_json<double>(writer, pFieldData, size, writeFloat);
					case serialization_type_id::c8: {
						if (pFieldData == nullptr || size == 0) {
							writer.value_null();
							return false;
						}
						const auto len = (uint32_t)GAIA_STRLEN((const char*)pFieldData, size);
						writer.value_string((const char*)pFieldData, len);
						return true;
					}
					default:
						writer.value_null();
						return false;
				}
			}

			inline bool read_runtime_field_json(
					ser_json& reader, uint8_t* pFieldData, serialization_type_id type, uint32_t size, bool& ok) {
				if (reader.parse_null()) {
					ok = false;
					return true;
				}

				switch (type) {
					case serialization_type_id::s8: {
						return read_runtime_field_json_int<int8_t>(reader, pFieldData, size, ok);
					}
					case serialization_type_id::u8: {
						return read_runtime_field_json_int<uint8_t>(reader, pFieldData, size, ok);
					}
					case serialization_type_id::s16: {
						return read_runtime_field_json_int<int16_t>(reader, pFieldData, size, ok);
					}
					case serialization_type_id::u16: {
						return read_runtime_field_json_int<uint16_t>(reader, pFieldData, size, ok);
					}
					case serialization_type_id::s32: {
						return read_runtime_field_json_int<int32_t>(reader, pFieldData, size, ok);
					}
					case serialization_type_id::u32: {
						return read_runtime_field_json_int<uint32_t>(reader, pFieldData, size, ok);
					}
					case serialization_type_id::s64: {
						return read_runtime_field_json_int<int64_t>(reader, pFieldData, size, ok);
					}
					case serialization_type_id::u64: {
						return read_runtime_field_json_int<uint64_t>(reader, pFieldData, size, ok);
					}
					case serialization_type_id::f32: {
						return read_runtime_field_json_float<float>(reader, pFieldData, size, ok);
					}
					case serialization_type_id::f64: {
						return read_runtime_field_json_float<double>(reader, pFieldData, size, ok);
					}
					case serialization_type_id::b: {
						if (pFieldData == nullptr || size != sizeof(bool)) {
							ok = false;
							return false;
						}
						bool v = false;
						if (!reader.parse_bool(v))
							return false;
						copy_field_bytes(pFieldData, size, v);
						return true;
					}
					case serialization_type_id::c8: {
						json_str_view str;
						if (!reader.parse_string_view(str))
							return false;
						if (pFieldData == nullptr || size == 0) {
							ok = false;
							return pFieldData != nullptr;
						}

						memset(pFieldData, 0, size);
						// Scalar 1-byte Char8 stores a single raw byte; multi-byte char buffers preserve a NUL terminator.
						const auto maxLen = size == 1 ? 1U : size - 1U;
						const auto strLen = (uint32_t)str.size();
						const auto copyLen = strLen < maxLen ? strLen : maxLen;
						if (strLen > maxLen)
							ok = false;
						if (copyLen > 0)
							memcpy(pFieldData, str.data(), copyLen);
						return true;
					}
					default:
						ok = false;
						return reader.skip_value();
				}
			}

			template <typename TByteSink>
			inline bool parse_json_byte_array(ser_json& reader, TByteSink& out) {
				bool more = false;
				if (!reader.parse_open('[', more))
					return false;
				if (!more)
					return true;

				uint8_t buf[256];
				uint32_t buffered = 0;
				while (more) {
					uint8_t byte = 0;
					if (!reader.parse_byte(byte))
						return false;

					buf[buffered++] = byte;
					if (buffered == (uint32_t)sizeof(buf)) {
						out.save_raw(buf, buffered, serialization_type_id::u8);
						buffered = 0;
					}

					if (!reader.parse_next(']', more))
						return false;
				}

				if (buffered != 0U)
					out.save_raw(buf, buffered, serialization_type_id::u8);
				return true;
			}
			//! \endcond
		} // namespace detail
	} // namespace ser
} // namespace gaia

#endif
