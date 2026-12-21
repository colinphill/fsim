// SPDX-License-Identifier: Apache-2.0
// The attempt automata of concurrent assertion directives in generated
// kernel code (static_kernel_sva_automaton.hpp), moved from
// static_kernel_codegen.cpp unchanged.
#include "static_kernel_sva_automaton.hpp"

#include "../runtime/simir_static_kernel_native.hpp"
#include "static_kernel_warm_manifest.hpp"

#include <llvm/Analysis/InstSimplifyFolder.h>
#include <llvm/IR/IRBuilder.h>
#include <llvm/IR/Intrinsics.h>
#include <llvm/IR/LLVMContext.h>
#include <llvm/IR/Module.h>

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace fsim::compiler {

namespace {

namespace detail = runtime::simir::static_kernel_detail;
using warm_manifest::sva_verify_enabled;

/// Generated code for a concurrent assertion directive's attempt automaton
/// (IEEE 1800-2023 16.14, 39.4.2; task #186): the plan is constant at kernel
/// build, so `sva::Monitor::tick` (Instance::step and Matcher::run of
/// src/runtime/sva_engine.cpp) is unrolled over it. One tick function per
/// directive and one matcher function per sequence work directly on the
/// attempt block (sva::AttemptStorage, layout in sva_storage.hpp) through the
/// block's entry in the kernel's table, reloaded at every use because growth
/// moves the block. The only helper is growth of a block region
/// (fsim_sk_sva_grow, a capacity reason), besides the monitor's creation at
/// its first tick, the attempt-start and step reports a library asked for,
/// the $assertoff filter and the FSIM_KERNEL_SVA_CHECK differential check.
///
/// Supported plans are those of sva_native_plan (simir_static_kernel_
/// compiled.cpp): a sequence, `not` of a sequence, or an implication or
/// followed-by of a sequence and a sequence or vacuous consequent, over
/// sequences of delays, forks, jumps, repetition counters and checks. The
/// record words written are exactly those of Instance::encode and
/// Matcher::encode, so the host decodes them (finish, kill, save).
class SvaAutomatonEmitter {
public:
    SvaAutomatonEmitter(llvm::Module& module, const detail::SvaNativePlan& plan,
        const bool check)
        : context_(module.getContext())
        , module_(module)
        , plan_(plan)
        , check_(check)
        , builder_(context_)
        , i8_(llvm::Type::getInt8Ty(context_))
        , i32_(llvm::Type::getInt32Ty(context_))
        , i64_(llvm::Type::getInt64Ty(context_))
        , i64t_(llvm::Type::getInt64Ty(context_))
        , ptr_(llvm::PointerType::getUnqual(context_))
    {
        // A recursive property (IEEE 1800-2023 16.12.17): a node reaches
        // itself through its children.
        std::vector<std::uint8_t> mark(plan.properties.size());
        const auto cyclic = [&](const auto& self, const std::size_t node) -> bool {
            if (node >= mark.size() || mark[node] == 2U) {
                return false;
            }
            if (mark[node] == 1U) {
                return true;
            }
            mark[node] = 1U;
            for (const auto child : plan.properties[node].children) {
                if (child >= 0 && self(self, static_cast<std::size_t>(child))) {
                    return true;
                }
            }
            mark[node] = 2U;
            return false;
        };
        recursive_ = cyclic(cyclic, plan.root);
    }

    /// The type of a plan's automaton (tick_function): `void (ptr frame,
    /// ptr registers, i32 at, i64 aux, i64 guards, i64 start, i64 disabled,
    /// i64 result, ptr positions)`. Everything of one tick site is an
    /// argument: the instruction's position `at`, its block entry `aux`,
    /// the register indices of the guards' word (the first chunk of a wide
    /// register), the start and disabled flags and the result, and the
    /// site's source positions (position_words), so that every site and
    /// template of a plan calls one function.
    [[nodiscard]] static llvm::FunctionType* automaton_type(llvm::LLVMContext& context)
    {
        auto* i64 = llvm::Type::getInt64Ty(context);
        auto* ptr = llvm::PointerType::getUnqual(context);
        return llvm::FunctionType::get(llvm::Type::getVoidTy(context),
            { ptr, ptr, llvm::Type::getInt32Ty(context), i64, i64, i64, i64, i64, ptr }, false);
    }

    /// The source positions of a plan, which its automaton reads from the
    /// site's table: each guard's line and column, then each step's of each
    /// sequence in order, then each property's (at least two words).
    [[nodiscard]] static std::vector<std::uint64_t> position_words(
        const detail::SvaNativePlan& plan)
    {
        std::vector<std::uint64_t> words;
        for (const auto& position : plan.guard_positions) {
            words.push_back(position.first);
            words.push_back(position.second);
        }
        for (const auto& sequence : plan.sequences) {
            for (const auto& step : sequence.code) {
                words.push_back(step.line);
                words.push_back(step.column);
            }
        }
        for (const auto& property : plan.properties) {
            words.push_back(property.line);
            words.push_back(property.column);
        }
        if (words.empty()) {
            words = { 0U, 0U };
        }
        return words;
    }

    /// The plan's automaton, an external function named `name` of
    /// automaton_type in this emitter's module.
    [[nodiscard]] llvm::Function* tick_function(const std::string& name)
    {
        const auto& plan = plan_;
        const auto root = plan.properties[plan.root];
        // Matcher functions of the sequences the root uses.
        std::vector<std::uint32_t> sequences;
        const bool tree_root = !plain_root();
        if (tree_root) {
            tree_sequences(plan.root, sequences);
        } else switch (root.kind) {
        case semantic::sva::PropertyKind::sequence:
            sequences.push_back(root.sequence);
            break;
        case semantic::sva::PropertyKind::negation:
            sequences.push_back(plan.properties[static_cast<std::size_t>(root.child)].sequence);
            break;
        default:
            sequences.push_back(root.sequence);
            if (plan.properties[static_cast<std::size_t>(root.child)].kind
                == semantic::sva::PropertyKind::sequence) {
                sequences.push_back(
                    plan.properties[static_cast<std::size_t>(root.child)].sequence);
            }
            break;
        }
        for (const auto sequence : sequences) {
            if (!matchers_.contains(sequence)) {
                matchers_.emplace(sequence, matcher_function(sequence));
            }
        }
        return build_tick(name);
    }

private:
    using Layout = runtime::sva::layout::Header;

    // ---- small builder vocabulary ----

    [[nodiscard]] llvm::Value* k(const std::uint64_t value)
    {
        return llvm::ConstantInt::get(i64_, value);
    }
    [[nodiscard]] llvm::Value* ks(const std::int64_t value)
    {
        return llvm::ConstantInt::get(i64_, static_cast<std::uint64_t>(value));
    }
    [[nodiscard]] llvm::Value* k32(const std::uint32_t value)
    {
        return llvm::ConstantInt::get(i32_, value);
    }
    [[nodiscard]] llvm::Value* h(const Layout field)
    {
        return k(static_cast<std::uint64_t>(field));
    }
    [[nodiscard]] llvm::BasicBlock* block(const char* name)
    {
        return llvm::BasicBlock::Create(context_, name, fn_);
    }
    [[nodiscard]] llvm::Value* add(llvm::Value* left, llvm::Value* right)
    {
        return builder_.CreateAdd(left, right);
    }
    [[nodiscard]] llvm::Value* add(llvm::Value* left, const std::uint64_t right)
    {
        return builder_.CreateAdd(left, k(right));
    }
    [[nodiscard]] llvm::Value* sub(llvm::Value* left, llvm::Value* right)
    {
        return builder_.CreateSub(left, right);
    }
    [[nodiscard]] llvm::Value* mul(llvm::Value* left, const std::uint64_t right)
    {
        return builder_.CreateMul(left, k(right));
    }
    [[nodiscard]] llvm::Value* ne0(llvm::Value* value)
    {
        return builder_.CreateICmpNE(value, k(0U));
    }

    /// A 64-bit local variable (an entry-block alloca), set to `initial`.
    [[nodiscard]] llvm::AllocaInst* var(const char* name, const std::uint64_t initial = 0U)
    {
        llvm::IRBuilder<> entry_builder(&fn_->getEntryBlock(), fn_->getEntryBlock().begin());
        auto* slot = entry_builder.CreateAlloca(i64_, nullptr, name);
        builder_.CreateStore(k(initial), slot);
        return slot;
    }
    [[nodiscard]] llvm::AllocaInst* array(const char* name, const std::uint64_t words)
    {
        llvm::IRBuilder<> entry_builder(&fn_->getEntryBlock(), fn_->getEntryBlock().begin());
        return entry_builder.CreateAlloca(llvm::ArrayType::get(i64_, words), nullptr, name);
    }
    [[nodiscard]] llvm::Value* get(llvm::AllocaInst* slot)
    {
        return builder_.CreateLoad(i64_, slot);
    }
    void set(llvm::AllocaInst* slot, llvm::Value* value)
    {
        builder_.CreateStore(value, slot);
    }
    /// Word `index` (a value or constant) of an array local.
    [[nodiscard]] llvm::Value* element(llvm::AllocaInst* local, const std::uint64_t index)
    {
        return builder_.CreateConstInBoundsGEP2_64(local->getAllocatedType(), local, 0U, index);
    }

    /// The attempt block's base, from the kernel's table entry.
    [[nodiscard]] llvm::Value* base()
    {
        return builder_.CreateLoad(ptr_, slot_addr_);
    }
    [[nodiscard]] llvm::Value* word_at(llvm::Value* index)
    {
        return builder_.CreateInBoundsGEP(i64_, base(), index);
    }
    [[nodiscard]] llvm::Value* rd(llvm::Value* index)
    {
        return builder_.CreateLoad(i64_, word_at(index));
    }
    [[nodiscard]] llvm::Value* rd(const Layout field)
    {
        return rd(h(field));
    }
    void wr(llvm::Value* index, llvm::Value* value)
    {
        builder_.CreateStore(value, word_at(index));
    }
    void wr(const Layout field, llvm::Value* value)
    {
        wr(h(field), value);
    }
    /// A word of the current heap (the records being read), `index` from its
    /// start.
    [[nodiscard]] llvm::Value* old_word(llvm::Value* index)
    {
        return rd(add(rd(runtime::sva::layout::h_heap_off), index));
    }
    /// `old_word(index)` when `condition` (an i64 0 or 1), else 0: the read
    /// itself is skipped, since an index past the record may lie outside the
    /// block.
    [[nodiscard]] llvm::Value* guarded_old(llvm::Value* condition, llvm::Value* index)
    {
        auto* result = var("guarded");
        if_then(ne0(condition), [&] { set(result, old_word(index)); });
        return get(result);
    }
    /// Word `index` of the alternate heap (the records being written).
    [[nodiscard]] llvm::Value* alt_index(llvm::Value* index)
    {
        return add(rd(runtime::sva::layout::h_heap_alt_off), index);
    }
    void alt_put(llvm::Value* index, llvm::Value* value)
    {
        wr(alt_index(index), value);
    }

    template <typename Then>
    void if_then(llvm::Value* condition, const Then& then)
    {
        auto* yes = block("then");
        auto* merge = block("merge");
        builder_.CreateCondBr(condition, yes, merge);
        builder_.SetInsertPoint(yes);
        then();
        if (builder_.GetInsertBlock()->getTerminator() == nullptr) {
            builder_.CreateBr(merge);
        }
        builder_.SetInsertPoint(merge);
    }
    template <typename Then, typename Otherwise>
    void if_else(llvm::Value* condition, const Then& then, const Otherwise& otherwise)
    {
        auto* yes = block("then");
        auto* no = block("else");
        auto* merge = block("merge");
        builder_.CreateCondBr(condition, yes, no);
        builder_.SetInsertPoint(yes);
        then();
        if (builder_.GetInsertBlock()->getTerminator() == nullptr) {
            builder_.CreateBr(merge);
        }
        builder_.SetInsertPoint(no);
        otherwise();
        if (builder_.GetInsertBlock()->getTerminator() == nullptr) {
            builder_.CreateBr(merge);
        }
        builder_.SetInsertPoint(merge);
    }
    /// `for (index = 0; index < count; ++index) body(index)` over a local.
    template <typename Body>
    void for_count(llvm::AllocaInst* index, llvm::Value* count, const Body& body)
    {
        auto* head = block("for");
        auto* step = block("for_body");
        auto* done = block("for_done");
        set(index, k(0U));
        builder_.CreateBr(head);
        builder_.SetInsertPoint(head);
        builder_.CreateCondBr(builder_.CreateICmpULT(get(index), count), step, done);
        builder_.SetInsertPoint(step);
        body();
        if (builder_.GetInsertBlock()->getTerminator() == nullptr) {
            set(index, add(get(index), 1U));
            builder_.CreateBr(head);
        }
        builder_.SetInsertPoint(done);
    }

    // ---- helper calls ----

    /// Returns from the function (value `exit_value_`) when a helper set the
    /// frame's status (an error captured by the host).
    void check_status()
    {
        auto* status = builder_.CreateLoad(i32_, builder_.CreateConstInBoundsGEP1_64(i8_, frame_, 40U));
        auto* next = block("ok");
        builder_.CreateCondBr(builder_.CreateICmpNE(status, k32(0U)), failure_, next);
        builder_.SetInsertPoint(next);
    }
    /// Growth of block region `region` to `needed` rows or words.
    void grow(const std::uint32_t region, llvm::Value* needed)
    {
        auto* type = llvm::FunctionType::get(llvm::Type::getVoidTy(context_),
            { ptr_, i32_, i32_, i64_ }, false);
        auto* callee = module_.getOrInsertFunction("fsim_sk_sva_grow", type).getCallee();
        builder_.CreateCall(type, callee, { frame_, at_, k32(region), needed });
        check_status();
    }
    /// Room for `words` more words in the alternate heap.
    void reserve_alt(llvm::Value* words)
    {
        auto* needed = add(rd(runtime::sva::layout::h_heap_alt_used), words);
        if_then(builder_.CreateICmpUGT(needed, rd(runtime::sva::layout::h_heap_cap)), [&] {
            grow(5U, needed);
        });
    }
    void reserve_alt(const std::uint64_t words)
    {
        reserve_alt(k(words));
    }

    /// Appends one record to ring (`count`, `cap`, `head`, `off`) of
    /// `region`: the values go to the next slot (grown when full).
    void ring_push(const Layout count_field, const Layout cap_field, const Layout head_field,
        const Layout off_field, const std::uint32_t region, const std::uint64_t stride,
        const std::vector<llvm::Value*>& values)
    {
        auto* count = rd(count_field);
        if_then(builder_.CreateICmpEQ(count, rd(cap_field)), [&] {
            grow(region, add(count, 1U));
        });
        auto* capacity = rd(cap_field);
        auto* slot = builder_.CreateAnd(add(rd(head_field), count), sub(capacity, k(1U)));
        auto* at_word = add(rd(off_field), mul(slot, stride));
        for (std::size_t index = 0U; index < values.size(); ++index) {
            wr(add(at_word, index), values[index]);
        }
        wr(count_field, add(count, 1U));
    }
    void push_outcome(llvm::Value* code, llvm::Value* started, llvm::Value* line,
        llvm::Value* column)
    {
        namespace l = runtime::sva::layout;
        ring_push(l::h_outcomes_count, l::h_outcomes_cap, l::h_outcomes_head,
            l::h_outcomes_off, 1U, l::outcome_stride, { code, started, line, column });
    }

    /// Bit `bit` of the known-one words of register `reg` (a guard, the start
    /// or disabled flag): the a word's bit set and the b word's clear.
    [[nodiscard]] llvm::Value* known_one(llvm::Value* reg, const std::uint32_t bit)
    {
        auto* at_word = mul(add(reg, bit / 64U), 2U);
        auto* a = builder_.CreateLoad(i64_, builder_.CreateInBoundsGEP(i64_, registers_, at_word));
        auto* b = builder_.CreateLoad(i64_,
            builder_.CreateInBoundsGEP(i64_, registers_, add(at_word, 1U)));
        auto* mask = k(std::uint64_t { 1 } << (bit % 64U));
        return builder_.CreateAnd(ne0(builder_.CreateAnd(a, mask)),
            builder_.CreateICmpEQ(builder_.CreateAnd(b, mask), k(0U)));
    }

    /// Whether guard `guard` of the tick's sampled booleans is a known one.
    [[nodiscard]] llvm::Value* known_one_guard(const std::uint32_t guard)
    {
        return known_one(guard_storage_, guard);
    }
    [[nodiscard]] static unsigned next_function_id()
    {
        static std::atomic<unsigned> counter { 0U };
        return ++counter;
    }

    // ---- the plan's constants ----

    /// CompiledPlan::state_id (39.4.2): the id of program counter `pc` of
    /// sequence `sequence`.
    [[nodiscard]] std::int64_t state_id(const std::uint32_t sequence, std::uint32_t pc) const
    {
        const auto& code = plan_.sequences[sequence].code;
        const auto settle = [&](std::uint32_t at) {
            while (at < code.size()
                && (code[at].op == semantic::sva::Op::delay
                    || code[at].op == semantic::sva::Op::counter_set
                    || code[at].op == semantic::sva::Op::counter_increment
                    || code[at].op == semantic::sva::Op::throughout_begin
                    || code[at].op == semantic::sva::Op::first_match_begin
                    || code[at].op == semantic::sva::Op::instance_begin
                    || code[at].op == semantic::sva::Op::instance_end)) {
                ++at;
            }
            return at;
        };
        pc = settle(pc);
        if (pc == settle(0U)) {
            return 0;
        }
        if (pc >= code.size() || code[pc].op == semantic::sva::Op::match) {
            return 1;
        }
        return 2 + static_cast<std::int64_t>(plan_.sequences[sequence].state_base) + pc;
    }

    llvm::LLVMContext& context_;
    llvm::Module& module_;
    const detail::SvaNativePlan& plan_;
    bool check_ { };
    llvm::IRBuilder<> builder_;
    llvm::Type* i8_ { };
    llvm::Type* i32_ { };
    llvm::Type* i64_ { };
    llvm::IntegerType* i64t_ { };
    llvm::Type* ptr_ { };
    llvm::Function* fn_ { };
    llvm::Value* frame_ { };
    llvm::Value* registers_ { };
    llvm::Value* slot_addr_ { };
    llvm::BasicBlock* failure_ { };
    /// The site's arguments as the current function sees them (the tick's
    /// parameters; env[8] to env[10] in the matchers and the memo): the
    /// instruction's position (i32), the guards' register index (i64) and
    /// the position table (position_words).
    llvm::Value* at_ { };
    llvm::Value* guard_storage_ { };
    llvm::Value* positions_ { };
    std::map<std::uint32_t, llvm::Function*> matchers_;
    llvm::Value* env_ { };
    llvm::Value* tick_ { };
    llvm::Function* memo_ { };
    /// A recursive plan (16.12.17): each node's step is a function, reached
    /// through step_any_ by the node word of the record (a forwarded
    /// instance is a record of another node), and skip_any_ finds the end
    /// of any record.
    bool recursive_ { };
    llvm::Function* step_any_ { };
    llvm::Function* skip_any_ { };

    // ---- local variables (IEEE 1800-2023 16.10) ----
    //
    // A valuation of the plan's locals is locals_words() words (each local's
    // value chunks, then its unknown chunks); a thread keeps it in its
    // counter words from the sequence's locals_base, an instance record
    // after its ten header words. An expression's value for a valuation
    // comes from the block's memo (CompiledPlan::evaluate): a value the memo
    // lacks becomes a request (an unanswered entry), and the tick notes the
    // miss in env[6]; the tick that missed restores the block and returns
    // minus the requests (Monitor::tick).

    [[nodiscard]] std::uint64_t locals_words() const noexcept
    {
        return plan_.locals_words;
    }
    /// The words of an instance record's header: ten, then the locals.
    [[nodiscard]] std::uint64_t header_words() const noexcept
    {
        return 10U + plan_.locals_words;
    }
    [[nodiscard]] bool has_expressions() const noexcept
    {
        return !plan_.expression_target.empty();
    }
    /// The memo's result words of an entry (the widest expression).
    [[nodiscard]] std::uint64_t result_area() const noexcept
    {
        return plan_.memo_stride == 0U
            ? 1U
            : plan_.memo_stride - runtime::sva::layout::memo_e_locals - plan_.locals_words;
    }

    /// `void memo(frame, registers, slot_addr, env, expression, locals,
    /// out)`: CompiledPlan::evaluate of expression `expression` for the
    /// valuation at `locals` into the result_area() words at `out` (zero
    /// while unknown; a miss sets env[6]).
    [[nodiscard]] llvm::Function* memo_function()
    {
        namespace l = runtime::sva::layout;
        if (memo_ != nullptr) {
            return memo_;
        }
        auto* type = llvm::FunctionType::get(llvm::Type::getVoidTy(context_),
            { ptr_, ptr_, ptr_, ptr_, i64_, ptr_, ptr_ }, false);
        auto* saved_fn = fn_;
        auto* saved_frame = frame_;
        auto* saved_registers = registers_;
        auto* saved_slot = slot_addr_;
        auto* saved_failure = failure_;
        auto* saved_at = at_;
        auto* saved_guards = guard_storage_;
        auto* saved_positions = positions_;
        auto saved_point = builder_.saveIP();
        fn_ = llvm::Function::Create(type, llvm::Function::InternalLinkage,
            "fsim_sk_sva_memo_" + std::to_string(next_function_id()), module_);
        fn_->addFnAttr(llvm::Attribute::NoInline);
        fn_->addFnAttr(llvm::Attribute::NoUnwind);
        memo_ = fn_;
        frame_ = fn_->getArg(0);
        registers_ = fn_->getArg(1);
        slot_addr_ = fn_->getArg(2);
        auto* env = fn_->getArg(3);
        auto* expression = fn_->getArg(4);
        auto* locals = fn_->getArg(5);
        auto* out = fn_->getArg(6);
        auto* entry = block("entry");
        failure_ = block("failure");
        builder_.SetInsertPoint(failure_);
        builder_.CreateRetVoid();
        builder_.SetInsertPoint(entry);
        load_site(env);
        const std::uint64_t stride = plan_.memo_stride;
        const std::uint64_t words = locals_words();
        const std::uint64_t results = result_area();
        const auto local_word = [&](const std::uint64_t index) {
            return builder_.CreateLoad(i64_, builder_.CreateConstInBoundsGEP1_64(i64_, locals, index));
        };
        const auto out_word = [&](const std::uint64_t index) {
            return builder_.CreateConstInBoundsGEP1_64(i64_, out, index);
        };
        const auto missed = [&] {
            builder_.CreateStore(k(1U), builder_.CreateConstInBoundsGEP1_64(i64_, env, 6U));
            for (std::uint64_t word = 0U; word < results; ++word) {
                builder_.CreateStore(k(0U), out_word(word));
            }
            builder_.CreateRetVoid();
        };
        auto* count = builder_.CreateUDiv(rd(l::h_memo_used), k(stride));
        auto* index = var("memo_entry");
        auto* head = block("memo_scan");
        auto* body = block("memo_body");
        auto* absent = block("memo_absent");
        set(index, k(0U));
        builder_.CreateBr(head);
        builder_.SetInsertPoint(head);
        builder_.CreateCondBr(builder_.CreateICmpULT(get(index), count), body, absent);
        builder_.SetInsertPoint(body);
        auto* at = add(rd(l::h_memo_off), mul(get(index), stride));
        llvm::Value* same = builder_.CreateICmpEQ(rd(add(at, l::memo_e_expression)), expression);
        for (std::uint64_t word = 0U; word < words; ++word) {
            same = builder_.CreateAnd(same,
                builder_.CreateICmpEQ(rd(add(at, l::memo_e_locals + word)), local_word(word)));
        }
        auto* found = block("memo_found");
        auto* next = block("memo_next");
        builder_.CreateCondBr(same, found, next);
        builder_.SetInsertPoint(next);
        set(index, add(get(index), 1U));
        builder_.CreateBr(head);
        builder_.SetInsertPoint(found);
        auto* known = block("memo_known");
        auto* waiting = block("memo_waiting");
        builder_.CreateCondBr(ne0(rd(add(at, l::memo_e_answered))), known, waiting);
        builder_.SetInsertPoint(waiting);
        missed();
        builder_.SetInsertPoint(known);
        {
            auto* result = add(rd(l::h_memo_off), mul(get(index), stride));
            for (std::uint64_t word = 0U; word < results; ++word) {
                builder_.CreateStore(rd(add(result, l::memo_e_locals + words + word)),
                    out_word(word));
            }
            builder_.CreateRetVoid();
        }
        // A new request: an unanswered entry with the valuation.
        builder_.SetInsertPoint(absent);
        auto* used = rd(l::h_memo_used);
        auto* needed = add(used, stride);
        if_then(builder_.CreateICmpUGT(needed, rd(l::h_memo_cap)), [&] { grow(7U, needed); });
        auto* first = add(rd(l::h_memo_off), rd(l::h_memo_used));
        wr(add(first, l::memo_e_expression), expression);
        wr(add(first, l::memo_e_answered), k(0U));
        for (std::uint64_t word = 0U; word < words; ++word) {
            wr(add(first, l::memo_e_locals + word), local_word(word));
        }
        for (std::uint64_t word = 0U; word < results; ++word) {
            wr(add(first, l::memo_e_locals + words + word), k(0U));
        }
        wr(l::h_memo_used, add(rd(l::h_memo_used), stride));
        wr(l::h_memo_pending, add(rd(l::h_memo_pending), 1U));
        missed();
        fn_ = saved_fn;
        frame_ = saved_frame;
        registers_ = saved_registers;
        slot_addr_ = saved_slot;
        failure_ = saved_failure;
        at_ = saved_at;
        guard_storage_ = saved_guards;
        positions_ = saved_positions;
        builder_.restoreIP(saved_point);
        return memo_;
    }

    /// CompiledPlan::evaluate of `expression` (a value) for the valuation
    /// at `locals` (a pointer) into `out` (an array of result_area() words).
    void evaluate(llvm::Value* expression, llvm::Value* locals, llvm::AllocaInst* out)
    {
        auto* function = memo_function();
        builder_.CreateCall(function->getFunctionType(), function,
            { frame_, registers_, slot_addr_, env_, expression,
                locals != nullptr ? locals : llvm::ConstantPointerNull::get(llvm::cast<llvm::PointerType>(ptr_)),
                builder_.CreateConstInBoundsGEP2_64(out->getAllocatedType(), out, 0U, 0U) });
        check_status();
    }
    /// CompiledPlan::truth: word 0 of the value is nonzero.
    [[nodiscard]] llvm::Value* truth(llvm::Value* expression, llvm::Value* locals)
    {
        auto* out = array("memo_value", result_area());
        evaluate(expression, locals, out);
        return ne0(builder_.CreateLoad(i64_, element(out, 0U)));
    }
    /// AttemptStorage::push_call: call `call` with the valuation at `locals`.
    void push_call(const std::uint32_t call, llvm::Value* locals)
    {
        namespace l = runtime::sva::layout;
        const std::uint64_t words = locals_words();
        auto* needed = add(rd(l::h_calls_used), 1U + words);
        if_then(builder_.CreateICmpUGT(needed, rd(l::h_calls_cap)), [&] { grow(8U, needed); });
        auto* at = add(rd(l::h_calls_off), rd(l::h_calls_used));
        wr(at, k(call));
        for (std::uint64_t word = 0U; word < words; ++word) {
            wr(add(at, 1U + word),
                builder_.CreateLoad(i64_, builder_.CreateConstInBoundsGEP1_64(i64_, locals, word)));
        }
        wr(l::h_calls_used, add(rd(l::h_calls_used), 1U + words));
    }
    /// Whether the valuation at `left` comes before the one at `right` (a
    /// std::set of valuation words: lexicographic, signed); `words` words
    /// each, `left_at`/`right_at` their word getters.
    [[nodiscard]] llvm::Value* precedes(const std::function<llvm::Value*(std::uint64_t)>& left,
        const std::function<llvm::Value*(std::uint64_t)>& right, const std::uint64_t words)
    {
        llvm::Value* less = llvm::ConstantInt::getFalse(context_);
        for (std::uint64_t word = words; word-- > 0U;) {
            auto* a = left(word);
            auto* b = right(word);
            less = builder_.CreateOr(builder_.CreateICmpSLT(a, b),
                builder_.CreateAnd(builder_.CreateICmpEQ(a, b), less));
        }
        return less;
    }

    // ---- the sequence matcher (Matcher::step and Matcher::run) ----

    /// The words of a sequence's threads: a thread is pc, clock, flags,
    /// switch_time, due_lo, due_hi, the counted counters, then the counted
    /// throughout entries (guard, from, line, column), the counted first_match
    /// groups and the join reference count (0). The working form keeps the
    /// maximum entries and groups the program can nest, unused ones zero; the
    /// record holds the used ones only (Matcher::encode).
    struct SeqShape {
        std::uint64_t counters { };
        std::uint64_t throughout { };
        std::uint64_t groups { };
        std::uint64_t off_nt { };
        std::uint64_t off_ng { };
        std::uint64_t joins { };
        std::uint64_t off_jr { };
        std::uint64_t words { };
        bool extended { };
    };

    [[nodiscard]] SeqShape shape_of(const std::uint32_t sequence) const
    {
        SeqShape shape;
        const auto& code = plan_.sequences[sequence].code;
        shape.counters = plan_.sequences[sequence].counters;
        // The slots of a thread's throughout entries, first_match groups and
        // join references: the deepest nesting of each on any path of the
        // program (a data-flow over the program counters; a begin op is
        // matched by its end op, a join's right operand and its continuation
        // start from the thread that began the join). The number of begin
        // ops bounds each, which also stops a loop that would grow one.
        std::array<std::uint64_t, 3> begins { };
        for (const auto& step : code) {
            begins[0] += step.op == semantic::sva::Op::throughout_begin ? 1U : 0U;
            begins[1] += step.op == semantic::sva::Op::first_match_begin ? 1U : 0U;
            begins[2] += step.op == semantic::sva::Op::join_begin ? 1U : 0U;
        }
        using Depth = std::array<std::uint64_t, 3>;
        std::vector<std::optional<Depth>> seen(code.size());
        std::vector<std::pair<std::size_t, Depth>> work;
        shape.throughout = shape.groups = shape.joins = 0U;
        const auto visit = [&](const std::size_t pc, const Depth depth) {
            if (pc >= code.size()) {
                return;
            }
            Depth merged = depth;
            if (seen[pc]) {
                bool grew = false;
                for (std::size_t kind = 0U; kind < 3U; ++kind) {
                    merged[kind] = std::max(depth[kind], (*seen[pc])[kind]);
                    grew = grew || merged[kind] != (*seen[pc])[kind];
                }
                if (!grew) {
                    return;
                }
            }
            for (std::size_t kind = 0U; kind < 3U; ++kind) {
                merged[kind] = std::min(merged[kind], begins[kind]);
            }
            seen[pc] = merged;
            work.emplace_back(pc, merged);
        };
        visit(0U, Depth { });
        while (!work.empty()) {
            const auto [pc, depth] = work.back();
            work.pop_back();
            shape.throughout = std::max(shape.throughout, depth[0]);
            shape.groups = std::max(shape.groups, depth[1]);
            shape.joins = std::max(shape.joins, depth[2]);
            const auto& step = code[pc];
            Depth next = depth;
            switch (step.op) {
            case semantic::sva::Op::fork:
                visit(step.a, depth);
                break;
            case semantic::sva::Op::jump:
                visit(step.a, depth);
                continue;
            case semantic::sva::Op::counter_branch:
                visit(step.b, depth);
                break;
            case semantic::sva::Op::throughout_begin:
                ++next[0];
                break;
            case semantic::sva::Op::throughout_end:
                next[0] -= next[0] != 0U ? 1U : 0U;
                break;
            case semantic::sva::Op::first_match_begin:
                ++next[1];
                break;
            case semantic::sva::Op::first_match_end:
                next[1] -= next[1] != 0U ? 1U : 0U;
                break;
            case semantic::sva::Op::join_begin: {
                // The continuation is the thread as it was; both operands
                // carry one more reference.
                visit(step.c, depth);
                ++next[2];
                visit(step.b, next);
                break;
            }
            case semantic::sva::Op::join_end:
            case semantic::sva::Op::match:
                continue;
            case semantic::sva::Op::check:
            case semantic::sva::Op::check_expression:
            case semantic::sva::Op::assign:
            case semantic::sva::Op::call:
            case semantic::sva::Op::delay:
            case semantic::sva::Op::counter_set:
            case semantic::sva::Op::counter_increment:
            case semantic::sva::Op::clock:
            case semantic::sva::Op::instance_begin:
            case semantic::sva::Op::instance_end:
                break;
            }
            shape.throughout = std::max(shape.throughout, next[0]);
            shape.groups = std::max(shape.groups, next[1]);
            shape.joins = std::max(shape.joins, next[2]);
            visit(pc + 1U, next);
        }
        shape.extended = shape.throughout != 0U || shape.groups != 0U || shape.joins != 0U;
        shape.off_nt = 7U + shape.counters;
        shape.off_ng = shape.off_nt + 1U + 4U * shape.throughout;
        shape.off_jr = shape.off_ng + 1U + shape.groups;
        shape.words = shape.off_jr + 1U + 2U * shape.joins;
        return shape;
    }

    /// The length in words of the encoded thread (Matcher::encode_thread) at
    /// `at` of the current heap: the header words, the counted throughout
    /// entries, groups and join references.
    [[nodiscard]] llvm::Value* encoded_thread_length(llvm::Value* at, const SeqShape& shape)
    {
        auto* throughout = old_word(add(at, shape.off_nt));
        auto* groups_at = add(add(at, shape.off_nt + 1U), mul(throughout, 4U));
        auto* groups = old_word(groups_at);
        auto* refs = old_word(add(add(groups_at, 1U), groups));
        return add(add(add(mul(throughout, 4U), groups), mul(refs, 2U)), shape.off_nt + 3U);
    }

    /// Whether sequence `sequence` holds sequence instances: its matcher
    /// record ends with their evaluations (Matcher::encode, 39.4.2).
    [[nodiscard]] bool instanced(const std::uint32_t sequence) const
    {
        return std::ranges::any_of(plan_.sequences[sequence].code,
            [](const detail::SvaNativeStep& step) {
                return step.op == semantic::sva::Op::instance_begin;
            });
    }

    /// The length in words of the matcher record (Matcher::encode) at
    /// `at` of the current heap: five words, the counted threads, the join
    /// count and the joins, then the counted evaluations of a sequence with
    /// instances (four words each). `at` may be garbage when `present` (an
    /// i64 0 or 1) is 0.
    [[nodiscard]] llvm::Value* matcher_record_length(llvm::Value* present, llvm::Value* at,
        const std::uint32_t sequence)
    {
        auto* body = matcher_body_length(present, at, sequence);
        if (!instanced(sequence)) {
            return body;
        }
        auto* evaluations = guarded_old(present, add(at, body));
        return add(add(body, mul(evaluations, 4U)), 1U);
    }

    /// The length of the matcher record at `at` short of its evaluations.
    [[nodiscard]] llvm::Value* matcher_body_length(llvm::Value* present, llvm::Value* at,
        const std::uint32_t sequence)
    {
        const auto shape = shape_of(sequence);
        auto* count = guarded_old(present, add(at, 4U));
        if (!shape.extended) {
            return add(builder_.CreateMul(count, k(shape.words)), 6U);
        }
        auto* position = var("record_end");
        set(position, add(at, 5U));
        auto* index = var("record_thread");
        for_count(index, count, [&] {
            set(position, add(get(position), encoded_thread_length(get(position), shape)));
        });
        if (shape.joins != 0U) {
            // The joins: id, kind, the continuation thread, then the two
            // counted sets of end ticks.
            auto* joins = guarded_old(present, get(position));
            set(position, add(get(position), 1U));
            auto* join = var("record_join");
            const std::uint64_t end_words = 1U + locals_words();
            for_count(join, joins, [&] {
                auto* thread = add(get(position), 2U);
                auto* ends = add(thread, encoded_thread_length(thread, shape));
                auto* second = add(add(ends, mul(old_word(ends), end_words)), 1U);
                set(position, add(add(second, mul(old_word(second), end_words)), 1U));
            });
            return sub(get(position), at);
        }
        return add(sub(get(position), at), 1U);
    }

    llvm::Value* position_table()
    {
        return positions_;
    }
    /// Word `index` of the site's position table.
    [[nodiscard]] llvm::Value* position_word(const std::uint64_t index)
    {
        return builder_.CreateLoad(i64_,
            builder_.CreateConstInBoundsGEP1_64(i64_, positions_, index));
    }
    /// The line of step `pc` of sequence `sequence` (position_words); its
    /// column is the next word.
    [[nodiscard]] std::uint64_t step_position(const std::uint32_t sequence,
        const std::size_t pc) const
    {
        std::uint64_t index = 2U * plan_.guard_positions.size();
        for (std::uint32_t before = 0U; before < sequence; ++before) {
            index += 2U * plan_.sequences[before].code.size();
        }
        return index + 2U * pc;
    }
    [[nodiscard]] std::uint64_t property_position(const std::uint64_t property) const
    {
        std::uint64_t index = 2U * plan_.guard_positions.size();
        for (const auto& sequence : plan_.sequences) {
            index += 2U * sequence.code.size();
        }
        return index + 2U * property;
    }
    /// Loads the site's arguments of a matcher or the memo from its env.
    void load_site(llvm::Value* env)
    {
        const auto env_word = [&](const std::uint64_t index) {
            return builder_.CreateLoad(i64_, builder_.CreateConstInBoundsGEP1_64(i64_, env, index));
        };
        at_ = builder_.CreateTrunc(env_word(8U), i32_);
        guard_storage_ = env_word(9U);
        positions_ = builder_.CreateIntToPtr(env_word(10U), ptr_);
    }

    /// The step events (39.4.2) of a check: when the attempt is stepping
    /// (env[2]), one record per passed or failed boolean. `guard` is a value:
    /// a throughout condition is read from the thread.
    void note_step(llvm::Value* env, const bool failure, const std::uint32_t sequence,
        const std::uint32_t from, const std::uint32_t to, llvm::Value* guard,
        llvm::Value* now)
    {
        namespace l = runtime::sva::layout;
        auto* stepping = builder_.CreateLoad(i64_,
            builder_.CreateConstInBoundsGEP1_64(i64_, env, 2U));
        if_then(ne0(stepping), [&] {
            auto* in_range = builder_.CreateICmpULT(guard, k(plan_.guard_positions.size()));
            auto* safe = builder_.CreateSelect(in_range, guard, k(0U));
            auto* table = position_table();
            auto* line = builder_.CreateSelect(in_range,
                builder_.CreateLoad(i64_, builder_.CreateInBoundsGEP(i64_, table, mul(safe, 2U))),
                k(0U));
            auto* column = builder_.CreateSelect(in_range,
                builder_.CreateLoad(i64_,
                    builder_.CreateInBoundsGEP(i64_, table, add(mul(safe, 2U), 1U))),
                k(0U));
            const auto env_word = [&](const std::uint64_t index) {
                return builder_.CreateLoad(i64_,
                    builder_.CreateConstInBoundsGEP1_64(i64_, env, index));
            };
            ring_push(l::h_events_count, l::h_events_cap, l::h_events_head,
                l::h_events_off, 3U, l::event_stride,
                { k(failure ? 1U : 0U), env_word(3U), env_word(1U),
                    ks(state_id(sequence, from)), ks(state_id(sequence, to)),
                    guard, k(sequence), now, line, column });
        });
    }

    /// Whether plan instance `instance` (a value) is watched: its bit of the
    /// block's h_inst_watched (layout::instance_watch_bit; 39.4.2).
    [[nodiscard]] llvm::Value* instance_watched(llvm::Value* instance)
    {
        namespace l = runtime::sva::layout;
        auto* bit = builder_.CreateShl(k(1U),
            builder_.CreateSelect(builder_.CreateICmpULT(instance, k(63U)), instance, k(63U)));
        return ne0(builder_.CreateAnd(rd(l::h_inst_watched), bit));
    }
    [[nodiscard]] llvm::Value* instance_watched(const std::uint32_t instance)
    {
        namespace l = runtime::sva::layout;
        return ne0(builder_.CreateAnd(rd(l::h_inst_watched),
            k(static_cast<std::uint64_t>(l::instance_watch_bit(instance)))));
    }
    /// An evaluation event of a watched instance (CompiledPlan::
    /// note_instance): the kind, the instance, the attempt's start (env[3])
    /// and the evaluation's time step (env[1]) (39.4.2 c and d).
    void note_instance(llvm::Value* kind, llvm::Value* instance)
    {
        namespace l = runtime::sva::layout;
        auto* attempt = builder_.CreateLoad(i64_, builder_.CreateConstInBoundsGEP1_64(i64_, env_, 3U));
        auto* time = builder_.CreateLoad(i64_, builder_.CreateConstInBoundsGEP1_64(i64_, env_, 1U));
        ring_push(l::h_inst_events_count, l::h_inst_events_cap, l::h_inst_events_head,
            l::h_inst_events_off, 9U, l::instance_event_stride, { kind, instance, attempt, time });
    }
    /// The events of property node `node`'s watched instances: `kind` for
    /// each (Instance::step).
    void note_property_instances(const std::uint32_t node, llvm::Value* kind)
    {
        for (const auto site : plan_.properties[node].instances) {
            if_then(instance_watched(site), [&] { note_instance(kind, k(site)); });
        }
    }

    /// Whether guard number `index` (a value) of the tick's sampled booleans
    /// is a known one.
    [[nodiscard]] llvm::Value* known_one_dynamic(llvm::Value* index)
    {
        auto* chunk = builder_.CreateAnd(builder_.CreateLShr(index, k(6U)), k(0xffffffffU));
        auto* shift = builder_.CreateAnd(index, k(63U));
        auto* at_word = mul(add(chunk, guard_storage_), 2U);
        auto* a = builder_.CreateLoad(i64_, builder_.CreateInBoundsGEP(i64_, registers_, at_word));
        auto* b = builder_.CreateLoad(i64_,
            builder_.CreateInBoundsGEP(i64_, registers_, add(at_word, 1U)));
        auto* bit_a = builder_.CreateAnd(builder_.CreateLShr(a, shift), k(1U));
        auto* bit_b = builder_.CreateAnd(builder_.CreateLShr(b, shift), k(1U));
        return builder_.CreateAnd(ne0(bit_a), builder_.CreateICmpEQ(bit_b, k(0U)));
    }

    /// `i64 matcher(frame, registers, slot_addr, env, in_off, start, point)`: Matcher::step of
    /// sequence `sequence` at tick env[0]. The matcher's input record is at
    /// `in_off` words into the current heap (-1: a new matcher started at
    /// `start`; in a multiclocked plan `start` is a time step and `point` the
    /// instance's start point flags, and the first thread waits on the
    /// sequence's leading clock as a switching thread does); its output record (Matcher::encode) follows the alternate
    /// heap's cursor, and the result has bit 0 set when the sequence matched
    /// and bit 1 when no thread is left (Matcher::dead). The position of the
    /// last boolean that ended a thread goes to env[4] and env[5].
    ///
    /// A sequence with throughout or first_match keeps its kept threads in the
    /// scratch log (tag 2) in working form and encodes them at the end, after
    /// the threads of a matched first_match group are dropped; the others
    /// write each kept thread to the output record as they go.
    [[nodiscard]] llvm::Function* matcher_function(const std::uint32_t sequence)
    {
        namespace l = runtime::sva::layout;
        const auto& code = plan_.sequences[sequence].code;
        const auto shape = shape_of(sequence);
        const std::uint64_t counters = shape.counters;
        const bool extended = shape.extended;
        const std::uint64_t thread_words = shape.words;
        const std::uint64_t off_nt = shape.off_nt;
        const std::uint64_t off_ng = shape.off_ng;
        // A scratch entry: a tag (0 a thread to run, 1 a visited key, 2 a kept
        // thread, 3 a matched group), a thread.
        const bool has_joins = shape.joins != 0U;
        const std::uint64_t off_jr = shape.off_jr;
        // A matcher with joins keeps five more words per entry: a join's id,
        // kind, the two sides' live flags and its alive flag; an end tick's
        // join and side.
        const std::uint64_t extras = has_joins ? 5U : 0U;
        const std::uint64_t entry_words = thread_words + 1U + extras;
        // The words that make a thread's key (Thread::key): all but the
        // positions of the throughout conditions.
        std::vector<std::uint64_t> key_words;
        for (std::uint64_t word = 0U; word < thread_words; ++word) {
            bool position = false;
            for (std::uint64_t entry = 0U; entry < shape.throughout; ++entry) {
                const auto first = off_nt + 1U + 4U * entry;
                position = position || word == first + 2U || word == first + 3U;
            }
            if (!position) {
                key_words.push_back(word);
            }
        }
        auto* type = llvm::FunctionType::get(i64_,
            { ptr_, ptr_, ptr_, ptr_, i64_, i64_, i64_, ptr_ }, false);
        auto* saved_env = env_;
        auto* saved_fn = fn_;
        auto* saved_frame = frame_;
        auto* saved_registers = registers_;
        auto* saved_slot = slot_addr_;
        auto* saved_failure = failure_;
        auto* saved_at = at_;
        auto* saved_guards = guard_storage_;
        auto* saved_positions = positions_;
        auto saved_point = builder_.saveIP();
        fn_ = llvm::Function::Create(type, llvm::Function::InternalLinkage,
            "fsim_sk_sva_matcher_" + std::to_string(next_function_id()), module_);
        fn_->addFnAttr(llvm::Attribute::NoInline);
        fn_->addFnAttr(llvm::Attribute::NoUnwind);
        auto* matcher = fn_;
        frame_ = fn_->getArg(0);
        registers_ = fn_->getArg(1);
        slot_addr_ = fn_->getArg(2);
        auto* env = fn_->getArg(3);
        auto* in_off = fn_->getArg(4);
        auto* start = fn_->getArg(5);
        auto* point = fn_->getArg(6);
        // The valuation of the local variables a new matcher starts with
        // (16.10; unused without locals).
        auto* start_locals = fn_->getArg(7);
        env_ = env;
        auto* entry = block("entry");
        failure_ = block("failure");
        builder_.SetInsertPoint(failure_);
        builder_.CreateRet(k(0U));
        builder_.SetInsertPoint(entry);
        load_site(env);

        const auto env_word = [&](const std::uint64_t index) {
            return builder_.CreateLoad(i64_, builder_.CreateConstInBoundsGEP1_64(i64_, env, index));
        };
        llvm::Value* now = env_word(0U);
        llvm::Value* entry_now = now;
        // A multiclocked sequence (16.13): each thread counts the ticks of
        // its own clock (Matcher::thread_now), so `now` is reloaded from this
        // slot at every program counter; time is the evaluation's time step.
        const bool multi = !plan_.clock_guards.empty();
        const std::uint64_t clock_count = plan_.clock_guards.size();
        auto* time_now = env_word(1U);
        auto* now_slot = multi ? var("now_slot") : nullptr;
        // Word `kind` (0 ticks, 1 time of the last tick, 2 ticked in this
        // evaluation) of clock `clock` in the block's clock words.
        const auto clock_word = [&](const std::uint64_t kind, llvm::Value* clock) {
            return rd(add(add(rd(l::h_clocks_off), kind * clock_count), clock));
        };
        auto* cur = array("thread", thread_words);
        auto* tmp = array("copy", thread_words);
        auto* queue_head = var("queue_head");
        auto* queue_tail = var("queue_tail");
        auto* out_count = var("threads");
        auto* matched = var("matched");
        // The distinct valuations of the locals the sequence matched with
        // (Matcher::matches; scratch entries tagged 7).
        auto* match_count = var("match_count");
        auto* fail_line = var("fail_line");
        auto* fail_column = var("fail_column");
        auto* next_group = var("next_group", 1U);
        auto* next_join = var("next_join", 1U);
        auto* thread_base = var("thread_base");
        auto* record_start = var("record_start");

        // The output record's matcher words: next_join, next_group, the last
        // failed boolean's position, the thread count (patched at the end).
        const auto has_input = builder_.CreateICmpSGE(in_off, ks(0));
        if_then(has_input, [&] {
            set(next_join, old_word(in_off));
            set(next_group, old_word(add(in_off, 1U)));
            set(fail_line, old_word(add(in_off, 2U)));
            set(fail_column, old_word(add(in_off, 3U)));
        });
        reserve_alt(5U);
        set(record_start, rd(l::h_heap_alt_used));
        alt_put(get(record_start), k(1U));
        alt_put(add(get(record_start), 4U), k(0U));
        wr(l::h_heap_alt_used, add(get(record_start), 5U));
        set(thread_base, add(get(record_start), 5U));
        wr(l::h_scratch_used, k(0U));

        // The scratch log: entries of entry_words words from h_scratch_off.
        const auto scratch_entry = [&](llvm::Value* index) {
            return add(rd(l::h_scratch_off), builder_.CreateMul(index, k(entry_words)));
        };
        // Appends an entry: tag, then the thread words (values, with the pc
        // possibly replaced), then the extra words of a matcher with joins.
        const auto scratch_push = [&](const std::uint64_t tag,
                                      const std::function<llvm::Value*(std::uint64_t)>& word,
                                      const std::array<llvm::Value*, 5>& extra
                                      = std::array<llvm::Value*, 5> { }) {
            auto* count = get(queue_tail);
            auto* needed = builder_.CreateMul(add(count, 1U), k(entry_words));
            if_then(builder_.CreateICmpUGT(needed, rd(l::h_scratch_cap)), [&] {
                grow(6U, needed);
            });
            auto* at_word = scratch_entry(count);
            wr(at_word, k(tag));
            for (std::uint64_t index = 0U; index < thread_words; ++index) {
                wr(add(at_word, index + 1U), word(index));
            }
            for (std::uint64_t index = 0U; index < extras; ++index) {
                wr(add(at_word, thread_words + 1U + index),
                    extra[index] != nullptr ? extra[index] : k(0U));
            }
            set(queue_tail, add(count, 1U));
            wr(l::h_scratch_used, builder_.CreateMul(get(queue_tail), k(entry_words)));
        };
        // The word `index` (a constant) of the extras of entry `entry_index`.
        const auto extra_at = [&](llvm::Value* entry_index, const std::uint64_t index) {
            return add(scratch_entry(entry_index), thread_words + 1U + index);
        };
        const auto cur_word = [&](const std::uint64_t index) {
            return builder_.CreateLoad(i64_, element(cur, index));
        };
        const auto cur_at = [&](llvm::Value* index) {
            return builder_.CreateInBoundsGEP(cur->getAllocatedType(), cur, { k(0U), index });
        };
        // The thread's local variables: its counter words from locals_base.
        const std::uint64_t locals_at = 7U + plan_.sequences[sequence].locals_base;
        const std::uint64_t local_count = locals_words();
        const auto locals_of = [&](llvm::AllocaInst* thread) -> llvm::Value* {
            return builder_.CreateConstInBoundsGEP2_64(thread->getAllocatedType(), thread, 0U,
                locals_at);
        };
        const auto start_local = [&](const std::uint64_t word) -> llvm::Value* {
            return builder_.CreateLoad(i64_,
                builder_.CreateConstInBoundsGEP1_64(i64_, start_locals, word - locals_at));
        };
        const auto is_local = [&](const std::uint64_t word) {
            return word >= locals_at && word < locals_at + local_count;
        };
        // A throughout entry's condition word (Matcher::condition): a guard,
        // or (bit 32) an expression over the thread's locals; and the guard
        // its step event reports (-1 for an expression).
        const auto condition_holds = [&](llvm::Value* word, llvm::AllocaInst* thread)
            -> llvm::Value* {
            if (!has_expressions()) {
                return known_one_dynamic(word);
            }
            auto* holds = var("condition_holds");
            auto* is_expression = ne0(builder_.CreateLShr(word, k(32U)));
            if_else(is_expression, [&] {
                set(holds, builder_.CreateZExt(
                    truth(builder_.CreateAnd(word, k(0xffff'ffffU)), locals_of(thread)), i64_));
            }, [&] { set(holds, builder_.CreateZExt(known_one_dynamic(word), i64_)); });
            return ne0(get(holds));
        };
        const auto step_guard = [&](llvm::Value* word) -> llvm::Value* {
            if (!has_expressions()) {
                return word;
            }
            return builder_.CreateSelect(ne0(builder_.CreateLShr(word, k(32U))), ks(-1), word);
        };
        const auto copy_cur = [&](llvm::AllocaInst* to) {
            for (std::uint64_t index = 0U; index < thread_words; ++index) {
                builder_.CreateStore(cur_word(index), element(to, index));
            }
        };
        // Whether the scratch entry at `entry_at` is tagged `tag` and has the
        // key of `source` (a word getter).
        const auto same_key = [&](const std::uint64_t tag, llvm::Value* entry_at,
                                  const std::function<llvm::Value*(std::uint64_t)>& source) {
            llvm::Value* equal = builder_.CreateICmpEQ(rd(entry_at), k(tag));
            for (const auto word : key_words) {
                equal = builder_.CreateAnd(equal,
                    builder_.CreateICmpEQ(rd(add(entry_at, word + 1U)), source(word)));
            }
            return equal;
        };

        // Decodes the encoded thread at `thread` of the current heap into the
        // working array `dest`; returns the position after it.
        const auto decode_thread = [&](llvm::AllocaInst* dest, llvm::Value* thread)
            -> llvm::Value* {
            const auto dest_at = [&](llvm::Value* index) {
                return builder_.CreateInBoundsGEP(dest->getAllocatedType(), dest,
                    { k(0U), index });
            };
            for (std::uint64_t word = 0U; word < thread_words; ++word) {
                builder_.CreateStore(k(0U), element(dest, word));
            }
            for (std::uint64_t word = 0U; word < off_nt; ++word) {
                builder_.CreateStore(old_word(add(thread, word)), element(dest, word));
            }
            auto* used = old_word(add(thread, off_nt));
            used = builder_.CreateSelect(builder_.CreateICmpUGT(used, k(shape.throughout)),
                k(shape.throughout), used);
            builder_.CreateStore(used, element(dest, off_nt));
            auto* entry_index = var("decode_entry");
            for_count(entry_index, used, [&] {
                for (std::uint64_t part = 0U; part < 4U; ++part) {
                    auto* slot = add(mul(get(entry_index), 4U), off_nt + 1U + part);
                    builder_.CreateStore(old_word(add(thread, slot)), dest_at(slot));
                }
            });
            auto* groups_at = add(add(thread, off_nt + 1U), mul(used, 4U));
            auto* groups = old_word(groups_at);
            groups = builder_.CreateSelect(builder_.CreateICmpUGT(groups, k(shape.groups)),
                k(shape.groups), groups);
            builder_.CreateStore(groups, element(dest, off_ng));
            auto* group_index = var("decode_group");
            for_count(group_index, groups, [&] {
                builder_.CreateStore(old_word(add(add(groups_at, 1U), get(group_index))),
                    dest_at(add(get(group_index), off_ng + 1U)));
            });
            auto* refs_at = add(add(groups_at, groups), 1U);
            auto* refs = old_word(refs_at);
            refs = builder_.CreateSelect(builder_.CreateICmpUGT(refs, k(shape.joins)),
                k(shape.joins), refs);
            builder_.CreateStore(refs, element(dest, off_jr));
            auto* ref_index = var("decode_ref");
            for_count(ref_index, refs, [&] {
                for (std::uint64_t part = 0U; part < 2U; ++part) {
                    auto* slot = add(mul(get(ref_index), 2U), off_jr + 1U + part);
                    builder_.CreateStore(
                        old_word(add(add(refs_at, 1U), add(mul(get(ref_index), 2U), part))),
                        dest_at(slot));
                }
            });
            return add(add(refs_at, mul(refs, 2U)), 1U);
        };

        // keep(thread): the thread joins the output unless an equal one has.
        const auto keep = [&](llvm::AllocaInst* source) {
            auto* found = var("found");
            auto* index = var("kept_scan");
            if (extended) {
                const auto source_word = [&](const std::uint64_t word) -> llvm::Value* {
                    return builder_.CreateLoad(i64_, element(source, word));
                };
                for_count(index, get(queue_tail), [&] {
                    set(found, builder_.CreateOr(get(found),
                        builder_.CreateZExt(
                            same_key(2U, scratch_entry(get(index)), source_word), i64_)));
                });
                if_then(builder_.CreateICmpEQ(get(found), k(0U)), [&] {
                    scratch_push(2U, source_word);
                    set(out_count, add(get(out_count), 1U));
                });
                return;
            }
            for_count(index, get(out_count), [&] {
                auto* first = add(get(thread_base), builder_.CreateMul(get(index), k(thread_words)));
                llvm::Value* equal = llvm::ConstantInt::getTrue(context_);
                for (std::uint64_t word = 0U; word < thread_words; ++word) {
                    equal = builder_.CreateAnd(equal,
                        builder_.CreateICmpEQ(
                            rd(alt_index(add(first, word))),
                            builder_.CreateLoad(i64_, element(source, word))));
                }
                set(found, builder_.CreateOr(get(found), builder_.CreateZExt(equal, i64_)));
            });
            if_then(builder_.CreateICmpEQ(get(found), k(0U)), [&] {
                reserve_alt(thread_words);
                auto* first = rd(l::h_heap_alt_used);
                for (std::uint64_t word = 0U; word < thread_words; ++word) {
                    alt_put(add(first, word), builder_.CreateLoad(i64_, element(source, word)));
                }
                wr(l::h_heap_alt_used, add(first, thread_words));
                set(out_count, add(get(out_count), 1U));
            });
        };

        // Matcher::step for a multiclocked sequence, on the thread in `cur`:
        // a thread on a clock that did not tick waits, one switching clocks
        // (or a sequence started at a point) waits for its clock's first tick
        // at or after, or strictly after, the switch time, which the time of
        // the clock's last tick tells; the waiting ones are kept at once
        // (before any thread runs) and the result is 0. A thread that goes on
        // has its window set when it stops switching.
        const auto classify = [&]() -> llvm::Value* {
            auto* runnable = var("seed_runs", 1U);
            auto* clock = cur_word(1U);
            auto* flags = cur_word(2U);
            if_else(ne0(builder_.CreateAnd(flags, k(1U))), [&] {
                auto* switched = cur_word(3U);
                auto* last = clock_word(1U, clock);
                auto* wait = builder_.CreateOr(builder_.CreateICmpSLT(last, switched),
                    builder_.CreateAnd(builder_.CreateICmpEQ(last, switched),
                        builder_.CreateICmpEQ(builder_.CreateAnd(flags, k(2U)), k(0U))));
                if_else(wait, [&] { set(runnable, k(0U)); }, [&] {
                    builder_.CreateStore(builder_.CreateAnd(flags, k(2U)), element(cur, 2U));
                    auto* ticks = clock_word(0U, clock);
                    builder_.CreateStore(ticks, element(cur, 4U));
                    builder_.CreateStore(ticks, element(cur, 5U));
                });
            }, [&] {
                if_then(builder_.CreateICmpEQ(clock_word(2U, clock), k(0U)), [&] {
                    set(runnable, k(0U));
                });
            });
            if_then(builder_.CreateICmpEQ(get(runnable), k(0U)), [&] { keep(cur); });
            return get(runnable);
        };
        // The evaluations of the watched instances of a sequence with
        // instances (Matcher::decode, 39.4.2): scratch entries tagged 8
        // (instance, tag, clock, flags) in the record's order, before any
        // thread runs; evaluation_matched_now (4) is set within the step.
        const bool with_instances = instanced(sequence);
        if (with_instances) {
            if_then(has_input, [&] {
                auto* tail = add(in_off, matcher_body_length(k(1U), in_off, sequence));
                auto* count = old_word(tail);
                auto* index = var("seed_evaluation");
                for_count(index, count, [&] {
                    auto* first = add(add(tail, 1U), mul(get(index), 4U));
                    scratch_push(8U, [&](const std::uint64_t word) -> llvm::Value* {
                        return word < 4U ? old_word(add(first, word)) : k(0U);
                    });
                });
            });
        }
        // The evaluation entry of instance `instance` (a constant) with tag
        // `tag`: its scratch entry index, or -1.
        const auto find_evaluation = [&](const std::uint32_t instance, llvm::Value* tag) {
            auto* found = var("evaluation_found", ~std::uint64_t { 0 });
            auto* index = var("evaluation_scan");
            for_count(index, get(queue_tail), [&] {
                auto* at_entry = scratch_entry(get(index));
                auto* same = builder_.CreateAnd(builder_.CreateICmpEQ(rd(at_entry), k(8U)),
                    builder_.CreateAnd(
                        builder_.CreateICmpEQ(rd(add(at_entry, 1U)), k(instance)),
                        builder_.CreateICmpEQ(rd(add(at_entry, 2U)), tag)));
                if_then(same, [&] { set(found, get(index)); });
            });
            return get(found);
        };
        // Seed the queue with the input threads, or a new matcher's one.
        if_else(has_input, [&] {
            auto* count = old_word(add(in_off, 4U));
            auto* index = var("seed");
            if (!extended) {
                for_count(index, count, [&] {
                    auto* first = add(add(in_off, 5U), builder_.CreateMul(get(index), k(thread_words)));
                    if (multi) {
                        for (std::uint64_t word = 0U; word < thread_words; ++word) {
                            builder_.CreateStore(old_word(add(first, word)), element(cur, word));
                        }
                        auto* runnable = classify();
                        if_then(ne0(runnable), [&] {
                            scratch_push(0U, [&](const std::uint64_t word) {
                                return cur_word(word);
                            });
                        });
                        return;
                    }
                    scratch_push(0U, [&](const std::uint64_t word) {
                        return old_word(add(first, word));
                    });
                });
                return;
            }
            // Each thread is decoded into the working form; a thread whose
            // throughout condition fails does not run (Matcher::step).
            auto* position = var("seed_position");
            set(position, add(in_off, 5U));
            for_count(index, count, [&] {
                set(position, decode_thread(cur, get(position)));
                auto* used = cur_word(off_nt);
                // throughout: kept = from < 0 || from > tick || the guard holds.
                auto* alive = var("seed_alive", 1U);
                llvm::Value* seed_tick = now;
                if (multi) {
                    set(alive, classify());
                    seed_tick = clock_word(0U, cur_word(1U));
                }
                auto* check_index = var("seed_check");
                for_count(check_index, used, [&] {
                    if_then(ne0(get(alive)), [&] {
                        auto* slot = add(mul(get(check_index), 4U), off_nt + 1U);
                        auto* from = builder_.CreateLoad(i64_, cur_at(add(slot, 1U)));
                        auto* guard = builder_.CreateLoad(i64_, cur_at(slot));
                        auto* before = builder_.CreateOr(builder_.CreateICmpSLT(from, ks(0)),
                            builder_.CreateICmpSGT(from, seed_tick));
                        auto* open = block("throughout_open");
                        auto* done = block("throughout_done");
                        builder_.CreateCondBr(before, done, open);
                        builder_.SetInsertPoint(open);
                        auto* holds = condition_holds(guard, cur);
                        auto* broken = block("throughout_broken");
                        builder_.CreateCondBr(holds, done, broken);
                        builder_.SetInsertPoint(broken);
                        set(fail_line, builder_.CreateLoad(i64_, cur_at(add(slot, 2U))));
                        set(fail_column, builder_.CreateLoad(i64_, cur_at(add(slot, 3U))));
                        set(alive, k(0U));
                        builder_.CreateBr(done);
                        builder_.SetInsertPoint(done);
                    });
                });
                if_then(ne0(get(alive)), [&] {
                    scratch_push(0U, [&](const std::uint64_t word) { return cur_word(word); });
                });
            });
            if (!has_joins) {
                return;
            }
            // The joins: a continuation thread and the end ticks of each side
            // (Matcher::decode); the entries keep the records' order, which is
            // the order of the ids.
            auto* join_count = old_word(get(position));
            set(position, add(get(position), 1U));
            auto* join_index = var("seed_join");
            for_count(join_index, join_count, [&] {
                auto* id = old_word(get(position));
                auto* kind = old_word(add(get(position), 1U));
                auto* ends_at = var("seed_ends");
                set(ends_at, decode_thread(tmp, add(get(position), 2U)));
                scratch_push(4U,
                    [&](const std::uint64_t word) {
                        return builder_.CreateLoad(i64_, element(tmp, word));
                    },
                    std::array<llvm::Value*, 5> { id, kind, k(0U), k(0U), k(1U) });
                // An end is its tick, then the valuation of the locals
                // (16.10; thread words 1 on in the entry).
                for (std::uint64_t side = 0U; side < 2U; ++side) {
                    auto* ends = old_word(get(ends_at));
                    auto* end_index = var("seed_end");
                    for_count(end_index, ends, [&] {
                        auto* first = add(add(get(ends_at), 1U),
                            mul(get(end_index), 1U + local_count));
                        scratch_push(5U,
                            [&](const std::uint64_t word) -> llvm::Value* {
                                return word <= local_count ? old_word(add(first, word)) : k(0U);
                            },
                            std::array<llvm::Value*, 5> { id, k(side), nullptr, nullptr,
                                nullptr });
                    });
                    set(ends_at, add(add(get(ends_at), mul(ends, 1U + local_count)), 1U));
                }
                set(position, get(ends_at));
            });
        }, [&] {
            if (multi) {
                // A matcher of a multiclocked plan starts at a point: its
                // first thread switches to the sequence's leading clock
                // (Matcher's point constructor) and is classified as any.
                const auto leading = sequence_clock(sequence);
                for (std::uint64_t word = 0U; word < thread_words; ++word) {
                    llvm::Value* value = k(0U);
                    if (word == 1U) {
                        value = k(leading);
                    } else if (word == 2U) {
                        value = builder_.CreateOr(k(1U),
                            builder_.CreateSelect(ne0(builder_.CreateAnd(point, k(1024U))),
                                k(2U), k(0U)));
                    } else if (word == 3U) {
                        value = start;
                    } else if (word == 6U) {
                        value = k(counters);
                    } else if (is_local(word)) {
                        value = start_local(word);
                    }
                    builder_.CreateStore(value, element(cur, word));
                }
                auto* runnable = classify();
                if_then(ne0(runnable), [&] {
                    scratch_push(0U, [&](const std::uint64_t word) { return cur_word(word); });
                });
                return;
            }
            scratch_push(0U, [&](const std::uint64_t word) -> llvm::Value* {
                if (word == 4U || word == 5U) {
                    return start;
                }
                if (word == 6U) {
                    return k(counters);
                }
                if (is_local(word)) {
                    return start_local(word);
                }
                return k(0U);
            });
        });

        auto* loop = block("next_thread");
        auto* finish = block("finish");
        builder_.CreateBr(loop);
        builder_.SetInsertPoint(loop);
        auto* pop = block("pop");
        builder_.CreateCondBr(builder_.CreateICmpULT(get(queue_head), get(queue_tail)), pop, finish);
        builder_.SetInsertPoint(pop);
        auto* entry_index = get(queue_head);
        set(queue_head, add(entry_index, 1U));
        auto* entry_at = scratch_entry(entry_index);
        auto* run = block("run_thread");
        builder_.CreateCondBr(ne0(rd(entry_at)), loop, run);
        builder_.SetInsertPoint(run);
        for (std::uint64_t word = 0U; word < thread_words; ++word) {
            builder_.CreateStore(rd(add(entry_at, word + 1U)), element(cur, word));
        }
        if (multi) {
            set(now_slot, clock_word(0U, cur_word(1U)));
        }

        // One block per program counter; a thread that runs past the program
        // ends (Matcher::run's loop condition).
        std::vector<llvm::BasicBlock*> pcs;
        for (std::size_t pc = 0U; pc < code.size(); ++pc) {
            pcs.push_back(block("pc"));
        }
        const auto goto_pc = [&](const std::uint64_t pc) {
            builder_.CreateBr(pc < pcs.size() ? pcs[pc] : loop);
        };
        auto* dispatch = builder_.CreateSwitch(cur_word(0U), loop, static_cast<unsigned>(pcs.size()));
        for (std::size_t pc = 0U; pc < pcs.size(); ++pc) {
            dispatch->addCase(llvm::ConstantInt::get(i64t_, pc), pcs[pc]);
        }
        const auto set_cur = [&](const std::uint64_t word, llvm::Value* value) {
            builder_.CreateStore(value, element(cur, word));
        };
        const auto push_copy_at = [&](const std::uint64_t target) {
            scratch_push(0U, [&](const std::uint64_t word) {
                return word == 0U ? k(target) : cur_word(word);
            });
        };
        constexpr std::int64_t unbounded = std::numeric_limits<std::int64_t>::max();
        // The join entries (tag 4) and the end ticks (tag 5) of the scratch log.
        // find_join: the entry index of the join `id`, or -1.
        const auto find_join = [&](llvm::Value* id) -> llvm::Value* {
            auto* found = var("join_found", ~std::uint64_t { 0 });
            auto* index = var("join_scan");
            for_count(index, get(queue_tail), [&] {
                auto* entry_at = scratch_entry(get(index));
                auto* same = builder_.CreateAnd(builder_.CreateICmpEQ(rd(entry_at), k(4U)),
                    builder_.CreateICmpEQ(rd(extra_at(get(index), 0U)), id));
                if_then(same, [&] { set(found, get(index)); });
            });
            return get(found);
        };
        // The end ticks of `side` of join `id`: how many, the earliest, and
        // whether `tick` is one.
        const auto ends_scan = [&](llvm::Value* id, llvm::Value* side, llvm::Value* tick,
                                   llvm::AllocaInst* count, llvm::AllocaInst* earliest,
                                   llvm::AllocaInst* present) {
            auto* index = var("ends_scan");
            for_count(index, get(queue_tail), [&] {
                auto* entry_at = scratch_entry(get(index));
                auto* same = builder_.CreateAnd(
                    builder_.CreateAnd(builder_.CreateICmpEQ(rd(entry_at), k(5U)),
                        builder_.CreateICmpEQ(rd(extra_at(get(index), 0U)), id)),
                    builder_.CreateICmpEQ(rd(extra_at(get(index), 1U)), side));
                if_then(same, [&] {
                    auto* value = rd(add(entry_at, 1U));
                    set(count, add(get(count), 1U));
                    set(earliest, builder_.CreateSelect(
                        builder_.CreateICmpSLT(value, get(earliest)), value, get(earliest)));
                    if (tick != nullptr) {
                        set(present, builder_.CreateOr(get(present),
                            builder_.CreateZExt(builder_.CreateICmpEQ(value, tick), i64_)));
                    }
                });
            });
        };
        const auto ends_count = [&](llvm::Value* id, llvm::Value* side) -> llvm::Value* {
            auto* count = var("ends_n");
            auto* earliest = var("ends_min", static_cast<std::uint64_t>(unbounded));
            auto* present = var("ends_present");
            ends_scan(id, side, nullptr, count, earliest, present);
            return get(count);
        };
        const auto ends_earliest = [&](llvm::Value* id, llvm::Value* side) -> llvm::Value* {
            auto* count = var("ends_n");
            auto* earliest = var("ends_min", static_cast<std::uint64_t>(unbounded));
            auto* present = var("ends_present");
            ends_scan(id, side, nullptr, count, earliest, present);
            return get(earliest);
        };
        const auto ends_has = [&](llvm::Value* id, llvm::Value* side,
                                  llvm::Value* tick) -> llvm::Value* {
            auto* count = var("ends_n");
            auto* earliest = var("ends_min", static_cast<std::uint64_t>(unbounded));
            auto* present = var("ends_present");
            ends_scan(id, side, tick, count, earliest, present);
            return get(present);
        };
        // A delay or repetition bound: a constant, or a word of the block's
        // bounds region (the plan's per-instance constants) plus its offset.
        const auto bound_value = [&](const std::int32_t slot, const std::int64_t offset)
            -> llvm::Value* {
            if (slot < 0) {
                return ks(offset);
            }
            return add(rd(add(rd(l::h_bounds_off), static_cast<std::uint64_t>(slot) + 1U)),
                static_cast<std::uint64_t>(offset));
        };
        // Matcher::settle: the thread ends at this tick (the code goes on with
        // its window moved past it), waits, or dies (the next thread runs).
        const auto settle = [&] {
            auto* due_lo = cur_word(4U);
            auto* due_hi = cur_word(5U);
            auto* end_lo = sub(due_lo, k(1U));
            auto* unbounded_hi = builder_.CreateICmpEQ(due_hi, ks(unbounded));
            auto* end_hi = builder_.CreateSelect(unbounded_hi, ks(unbounded), sub(due_hi, k(1U)));
            auto* after = block("settle_open");
            builder_.CreateCondBr(builder_.CreateICmpSLT(end_hi, now), loop, after);
            builder_.SetInsertPoint(after);
            auto* early = block("settle_early");
            auto* ends = block("settle_ends");
            builder_.CreateCondBr(builder_.CreateICmpSGT(end_lo, now), early, ends);
            builder_.SetInsertPoint(early);
            keep(cur);
            builder_.CreateBr(loop);
            builder_.SetInsertPoint(ends);
            if_then(builder_.CreateICmpSGT(end_hi, now), [&] {
                copy_cur(tmp);
                builder_.CreateStore(add(now, 2U), element(tmp, 4U));
                keep(tmp);
            });
            set_cur(4U, add(now, 1U));
            set_cur(5U, add(now, 1U));
        };
        // join_end of a plan with locals (Matcher::run): the end is the tick
        // and the thread's valuation; each pairing end of the other side
        // gives the continuation a valuation (the composite's locals, the
        // locals of this operand's set `b` from this end and of the other's
        // set `c` from that end; 16.10 d), and one continuation runs per
        // distinct valuation, in their order.
        const auto join_end_locals = [&](const detail::SvaNativeStep& step, llvm::Value* join,
                                         llvm::Value* id, llvm::Value* side) {
            const auto end_word = [&](llvm::Value* entry_index, const std::uint64_t word) {
                return rd(add(scratch_entry(entry_index), 1U + word));
            };
            auto* present = var("end_present");
            auto* scan = var("end_scan");
            for_count(scan, get(queue_tail), [&] {
                auto* entry_at = scratch_entry(get(scan));
                llvm::Value* same = builder_.CreateAnd(
                    builder_.CreateAnd(builder_.CreateICmpEQ(rd(entry_at), k(5U)),
                        builder_.CreateICmpEQ(rd(extra_at(get(scan), 0U)), id)),
                    builder_.CreateICmpEQ(rd(extra_at(get(scan), 1U)), side));
                same = builder_.CreateAnd(same,
                    builder_.CreateICmpEQ(end_word(get(scan), 0U), now));
                for (std::uint64_t word = 0U; word < local_count; ++word) {
                    same = builder_.CreateAnd(same, builder_.CreateICmpEQ(
                        end_word(get(scan), 1U + word), cur_word(locals_at + word)));
                }
                set(present, builder_.CreateOr(get(present), builder_.CreateZExt(same, i64_)));
            });
            if_then(builder_.CreateICmpEQ(get(present), k(0U)), [&] {
                scratch_push(5U,
                    [&](const std::uint64_t word) -> llvm::Value* {
                        if (word == 0U) {
                            return now;
                        }
                        return word <= local_count ? cur_word(locals_at + word - 1U) : k(0U);
                    },
                    std::array<llvm::Value*, 5> { id, side, nullptr, nullptr, nullptr });
            });
            // Where each word of a merged valuation comes from: 0 the
            // composite's continuation, 1 this end, 2 the other end.
            std::vector<std::uint8_t> from(local_count, 0U);
            const auto take = [&](const std::uint32_t set, const std::uint8_t source) {
                if (set == 0U) {
                    return;
                }
                for (const auto local : plan_.local_sets[set - 1U]) {
                    for (std::uint64_t word = 0U; word < plan_.local_size[local]; ++word) {
                        from[plan_.local_offset[local] + word] = source;
                    }
                }
            };
            take(step.b, 1U);
            take(step.c, 2U);
            auto* other = builder_.CreateXor(side, k(1U));
            auto* kind = rd(extra_at(join, 1U));
            auto* last = array("valuation_last", local_count);
            auto* best = array("valuation_best", local_count);
            auto* candidate = array("valuation", local_count);
            auto* have_last = var("have_last");
            auto* head = block("merge_next");
            auto* body = block("merge_pick");
            auto* done = block("merge_done");
            builder_.CreateBr(head);
            builder_.SetInsertPoint(head);
            auto* have_best = var("have_best");
            set(have_best, k(0U));
            auto* index = var("merge_scan");
            for_count(index, get(queue_tail), [&] {
                auto* entry_at = scratch_entry(get(index));
                auto* tick = end_word(get(index), 0U);
                auto* pairs = builder_.CreateSelect(builder_.CreateICmpEQ(kind, k(0U)),
                    builder_.CreateICmpSLE(tick, now), builder_.CreateICmpEQ(tick, now));
                auto* usable = builder_.CreateAnd(
                    builder_.CreateAnd(builder_.CreateICmpEQ(rd(entry_at), k(5U)),
                        builder_.CreateICmpEQ(rd(extra_at(get(index), 0U)), id)),
                    builder_.CreateAnd(
                        builder_.CreateICmpEQ(rd(extra_at(get(index), 1U)), other), pairs));
                if_then(usable, [&] {
                    for (std::uint64_t word = 0U; word < local_count; ++word) {
                        llvm::Value* value = nullptr;
                        switch (from[word]) {
                        case 1U:
                            value = cur_word(locals_at + word);
                            break;
                        case 2U:
                            value = end_word(get(index), 1U + word);
                            break;
                        default:
                            value = rd(add(add(scratch_entry(join), 1U), locals_at + word));
                            break;
                        }
                        builder_.CreateStore(value, element(candidate, word));
                    }
                    const auto word_of = [&](llvm::AllocaInst* values) {
                        return [&, values](const std::uint64_t word) -> llvm::Value* {
                            return builder_.CreateLoad(i64_, element(values, word));
                        };
                    };
                    auto* after = builder_.CreateOr(builder_.CreateICmpEQ(get(have_last), k(0U)),
                        precedes(word_of(last), word_of(candidate), local_count));
                    auto* better = builder_.CreateOr(builder_.CreateICmpEQ(get(have_best), k(0U)),
                        precedes(word_of(candidate), word_of(best), local_count));
                    if_then(builder_.CreateAnd(after, better), [&] {
                        for (std::uint64_t word = 0U; word < local_count; ++word) {
                            builder_.CreateStore(builder_.CreateLoad(i64_, element(candidate, word)),
                                element(best, word));
                        }
                        set(have_best, k(1U));
                    });
                });
            });
            builder_.CreateCondBr(ne0(get(have_best)), body, done);
            builder_.SetInsertPoint(body);
            scratch_push(0U, [&](const std::uint64_t word) -> llvm::Value* {
                if (word == 4U || word == 5U) {
                    return add(now, 1U);
                }
                if (is_local(word)) {
                    return builder_.CreateLoad(i64_, element(best, word - locals_at));
                }
                return rd(add(add(scratch_entry(join), 1U), word));
            });
            for (std::uint64_t word = 0U; word < local_count; ++word) {
                builder_.CreateStore(builder_.CreateLoad(i64_, element(best, word)),
                    element(last, word));
            }
            set(have_last, k(1U));
            builder_.CreateBr(head);
            builder_.SetInsertPoint(done);
            builder_.CreateBr(loop);
        };
        for (std::size_t pc = 0U; pc < code.size(); ++pc) {
            const auto& step = code[pc];
            builder_.SetInsertPoint(pcs[pc]);
            if (multi) {
                now = get(now_slot);
            }
            const auto pc32 = static_cast<std::uint32_t>(pc);
            switch (step.op) {
            case semantic::sva::Op::check:
            case semantic::sva::Op::check_expression: {
                // Matcher::run's check: the window against the tick, a thread
                // whose window stays open keeps a waiting copy, then the
                // sampled boolean (or the expression over the thread's
                // locals, 16.10, whose step reports no guard).
                const bool expression = step.op == semantic::sva::Op::check_expression;
                auto* checked = expression ? ks(-1) : k(step.a);
                auto* due_lo = cur_word(4U);
                auto* due_hi = cur_word(5U);
                auto* open = block("window_open");
                builder_.CreateCondBr(builder_.CreateICmpSLT(due_hi, now), loop, open);
                builder_.SetInsertPoint(open);
                auto* early = block("window_early");
                auto* due = block("window_due");
                builder_.CreateCondBr(builder_.CreateICmpSGT(due_lo, now), early, due);
                builder_.SetInsertPoint(early);
                keep(cur);
                builder_.CreateBr(loop);
                builder_.SetInsertPoint(due);
                auto* lingers = builder_.CreateICmpSGT(cur_word(5U), now);
                if_then(lingers, [&] {
                    copy_cur(tmp);
                    builder_.CreateStore(add(now, 1U), element(tmp, 4U));
                    keep(tmp);
                });
                auto* sampled = expression ? truth(k(step.a), locals_of(cur))
                                           : known_one_guard(step.a);
                auto* pass = block("guard_true");
                auto* reject = block("guard_false");
                builder_.CreateCondBr(sampled, pass, reject);
                builder_.SetInsertPoint(reject);
                set(fail_line, position_word(step_position(sequence, pc)));
                set(fail_column, position_word(step_position(sequence, pc) + 1U));
                if_then(builder_.CreateNot(lingers), [&] {
                    note_step(env, true, sequence, pc32, pc32 + 1U, checked, now);
                });
                builder_.CreateBr(loop);
                builder_.SetInsertPoint(pass);
                if (shape.throughout != 0U) {
                    // The conditions of the enclosing throughout operators are
                    // first checked at the operand's first boolean.
                    auto* index = var("start_entry");
                    auto* count = cur_word(off_nt);
                    auto* head = block("entry_head");
                    auto* body = block("entry_body");
                    auto* done = block("entry_done");
                    set(index, k(0U));
                    builder_.CreateBr(head);
                    builder_.SetInsertPoint(head);
                    builder_.CreateCondBr(builder_.CreateICmpULT(get(index), count), body, done);
                    builder_.SetInsertPoint(body);
                    auto* slot = add(mul(get(index), 4U), off_nt + 1U);
                    auto* from_at = cur_at(add(slot, 1U));
                    auto* next_entry = block("entry_next");
                    auto* unstarted = block("entry_unstarted");
                    builder_.CreateCondBr(
                        builder_.CreateICmpSLT(builder_.CreateLoad(i64_, from_at), ks(0)),
                        unstarted, next_entry);
                    builder_.SetInsertPoint(unstarted);
                    builder_.CreateStore(now, from_at);
                    auto* guard = builder_.CreateLoad(i64_, cur_at(slot));
                    auto* broken = block("entry_broken");
                    builder_.CreateCondBr(condition_holds(guard, cur), next_entry, broken);
                    builder_.SetInsertPoint(broken);
                    set(fail_line, builder_.CreateLoad(i64_, cur_at(add(slot, 2U))));
                    set(fail_column, builder_.CreateLoad(i64_, cur_at(add(slot, 3U))));
                    if_then(builder_.CreateNot(lingers), [&] {
                        note_step(env, true, sequence, pc32, pc32 + 1U, step_guard(guard), now);
                    });
                    builder_.CreateBr(loop);
                    builder_.SetInsertPoint(next_entry);
                    set(index, add(get(index), 1U));
                    builder_.CreateBr(head);
                    builder_.SetInsertPoint(done);
                }
                note_step(env, false, sequence, pc32, pc32 + 1U, checked, now);
                set_cur(4U, add(now, 1U));
                set_cur(5U, add(now, 1U));
                set_cur(0U, k(pc + 1U));
                goto_pc(pc + 1U);
                break;
            }
            case semantic::sva::Op::delay: {
                set_cur(4U, add(cur_word(4U), sub(bound_value(step.lo_slot, step.lo), k(1U))));
                if (step.hi_slot < 0 && step.hi == unbounded) {
                    set_cur(5U, ks(unbounded));
                } else {
                    auto* due_hi = cur_word(5U);
                    set_cur(5U, builder_.CreateSelect(
                        builder_.CreateICmpEQ(due_hi, ks(unbounded)), ks(unbounded),
                        add(due_hi, sub(bound_value(step.hi_slot, step.hi), k(1U)))));
                }
                set_cur(0U, k(pc + 1U));
                goto_pc(pc + 1U);
                break;
            }
            case semantic::sva::Op::fork:
                push_copy_at(step.a);
                set_cur(0U, k(pc + 1U));
                goto_pc(pc + 1U);
                break;
            case semantic::sva::Op::jump:
                set_cur(0U, k(step.a));
                goto_pc(step.a);
                break;
            case semantic::sva::Op::counter_set:
                set_cur(7U + step.a, k(0U));
                set_cur(0U, k(pc + 1U));
                goto_pc(pc + 1U);
                break;
            case semantic::sva::Op::counter_branch: {
                // A loop that returns with an unchanged state matched nothing
                // new (visited_): the thread's key words are the key.
                auto* seen = var("seen");
                auto* index = var("visit_scan");
                for_count(index, get(queue_tail), [&] {
                    set(seen, builder_.CreateOr(get(seen),
                        builder_.CreateZExt(
                            same_key(1U, scratch_entry(get(index)),
                                [&](const std::uint64_t word) -> llvm::Value* {
                                    return cur_word(word);
                                }),
                            i64_)));
                });
                auto* fresh = block("branch_fresh");
                builder_.CreateCondBr(ne0(get(seen)), loop, fresh);
                builder_.SetInsertPoint(fresh);
                scratch_push(1U, [&](const std::uint64_t word) { return cur_word(word); });
                auto* count = cur_word(7U + step.a);
                auto* leave = builder_.CreateICmpSGE(count, bound_value(step.lo_slot, step.lo));
                auto* repeat = step.hi_slot < 0 && step.hi == unbounded
                    ? static_cast<llvm::Value*>(llvm::ConstantInt::getTrue(context_))
                    : builder_.CreateICmpSLT(count, bound_value(step.hi_slot, step.hi));
                auto* both = block("branch_both");
                auto* only = block("branch_one");
                builder_.CreateCondBr(builder_.CreateAnd(leave, repeat), both, only);
                builder_.SetInsertPoint(both);
                push_copy_at(step.b);
                set_cur(0U, k(pc + 1U));
                goto_pc(pc + 1U);
                builder_.SetInsertPoint(only);
                auto* leave_only = block("branch_leave");
                auto* not_leave = block("branch_stay");
                builder_.CreateCondBr(leave, leave_only, not_leave);
                builder_.SetInsertPoint(leave_only);
                set_cur(0U, k(step.b));
                goto_pc(step.b);
                builder_.SetInsertPoint(not_leave);
                auto* repeat_only = block("branch_repeat");
                builder_.CreateCondBr(repeat, repeat_only, loop);
                builder_.SetInsertPoint(repeat_only);
                set_cur(0U, k(pc + 1U));
                goto_pc(pc + 1U);
                break;
            }
            case semantic::sva::Op::counter_increment: {
                llvm::Value* count = add(cur_word(7U + step.a), 1U);
                if (step.hi_slot < 0 && step.hi == unbounded) {
                    auto* low = bound_value(step.lo_slot, step.lo);
                    auto* cap = builder_.CreateSelect(
                        builder_.CreateICmpSGT(low, ks(1)), low, ks(1));
                    count = builder_.CreateSelect(builder_.CreateICmpSLT(count, cap), count, cap);
                }
                set_cur(7U + step.a, count);
                set_cur(0U, k(pc + 1U));
                goto_pc(pc + 1U);
                break;
            }
            case semantic::sva::Op::match:
                settle();
                set(matched, k(1U));
                if (local_count != 0U) {
                    // A valuation not seen at this step joins the matches.
                    auto* seen = var("match_seen");
                    auto* index = var("match_scan");
                    for_count(index, get(queue_tail), [&] {
                        auto* entry_at = scratch_entry(get(index));
                        llvm::Value* same = builder_.CreateICmpEQ(rd(entry_at), k(7U));
                        for (std::uint64_t word = 0U; word < local_count; ++word) {
                            same = builder_.CreateAnd(same,
                                builder_.CreateICmpEQ(rd(add(entry_at, 1U + word)),
                                    cur_word(locals_at + word)));
                        }
                        set(seen, builder_.CreateOr(get(seen), builder_.CreateZExt(same, i64_)));
                    });
                    if_then(builder_.CreateICmpEQ(get(seen), k(0U)), [&] {
                        scratch_push(7U, [&](const std::uint64_t word) -> llvm::Value* {
                            return word < local_count ? cur_word(locals_at + word) : k(0U);
                        });
                        set(match_count, add(get(match_count), 1U));
                    });
                }
                builder_.CreateBr(loop);
                break;
            case semantic::sva::Op::assign: {
                // A local variable assignment (16.10): an initialization
                // assignment (c 1) happens at the first tick of the
                // instance's evaluation, so its window is checked as a
                // check's (the thread ends up due at this tick).
                if (step.c == 1U) {
                    auto* open = block("assign_open");
                    builder_.CreateCondBr(builder_.CreateICmpSLT(cur_word(5U), now), loop, open);
                    builder_.SetInsertPoint(open);
                    auto* early = block("assign_early");
                    auto* due = block("assign_due");
                    builder_.CreateCondBr(builder_.CreateICmpSGT(cur_word(4U), now), early, due);
                    builder_.SetInsertPoint(early);
                    keep(cur);
                    builder_.CreateBr(loop);
                    builder_.SetInsertPoint(due);
                    if_then(builder_.CreateICmpSGT(cur_word(5U), now), [&] {
                        copy_cur(tmp);
                        builder_.CreateStore(add(now, 1U), element(tmp, 4U));
                        keep(tmp);
                    });
                    set_cur(4U, now);
                    set_cur(5U, now);
                }
                auto* value = array("assigned", result_area());
                evaluate(k(step.b), locals_of(cur), value);
                const auto offset = locals_at + plan_.local_offset[step.a];
                for (std::uint64_t word = 0U; word < plan_.local_size[step.a]; ++word) {
                    set_cur(offset + word, builder_.CreateLoad(i64_, element(value, word)));
                }
                set_cur(0U, k(pc + 1U));
                goto_pc(pc + 1U);
                break;
            }
            case semantic::sva::Op::call:
                // A subroutine call at an end point (16.11), queued with the
                // thread's locals.
                push_call(step.a, locals_of(cur));
                set_cur(0U, k(pc + 1U));
                goto_pc(pc + 1U);
                break;
            case semantic::sva::Op::instance_begin:
                // Matcher::begin_evaluation of a watched sequence instance
                // (39.4.2); otherwise one header test. The window does not
                // change: the evaluation starts at its first tick.
                if_then(instance_watched(step.a), [&] {
                    auto* due_lo = cur_word(4U);
                    auto* tag = add(builder_.CreateSelect(
                                        builder_.CreateICmpSGT(due_lo, now), due_lo, now),
                        1U);
                    set_cur(7U + step.b, tag);
                    if_then(builder_.CreateICmpEQ(find_evaluation(step.a, tag), ks(-1)), [&] {
                        auto* clock = cur_word(1U);
                        scratch_push(8U, [&](const std::uint64_t word) -> llvm::Value* {
                            switch (word) {
                            case 0U:
                                return k(step.a);
                            case 1U:
                                return tag;
                            case 2U:
                                return clock;
                            default:
                                return k(0U);
                            }
                        });
                    });
                });
                set_cur(0U, k(pc + 1U));
                goto_pc(pc + 1U);
                break;
            case semantic::sva::Op::instance_end:
                // Matcher::end_evaluation: the evaluation the thread carries
                // matched at this tick.
                if_then(instance_watched(step.a), [&] {
                    auto* found = find_evaluation(step.a, cur_word(7U + step.b));
                    if_then(builder_.CreateICmpNE(found, ks(-1)), [&] {
                        auto* flags = add(scratch_entry(found), 4U);
                        wr(flags, builder_.CreateOr(rd(flags), k(4U)));
                    });
                    set_cur(7U + step.b, k(0U));
                });
                set_cur(0U, k(pc + 1U));
                goto_pc(pc + 1U);
                break;
            case semantic::sva::Op::throughout_begin: {
                // `a throughout s`: the condition joins the thread, unstarted.
                auto* used = cur_word(off_nt);
                auto* slot = add(mul(used, 4U), off_nt + 1U);
                builder_.CreateStore(
                    k(step.a | (step.c == 1U ? std::uint64_t { 1 } << 32U : 0U)), cur_at(slot));
                builder_.CreateStore(ks(-1), cur_at(add(slot, 1U)));
                builder_.CreateStore(position_word(step_position(sequence, pc)),
                    cur_at(add(slot, 2U)));
                builder_.CreateStore(position_word(step_position(sequence, pc) + 1U),
                    cur_at(add(slot, 3U)));
                set_cur(off_nt, add(used, 1U));
                set_cur(0U, k(pc + 1U));
                goto_pc(pc + 1U);
                break;
            }
            case semantic::sva::Op::throughout_end: {
                settle();
                auto* used = cur_word(off_nt);
                if_then(ne0(used), [&] {
                    auto* slot = add(mul(sub(used, k(1U)), 4U), off_nt + 1U);
                    for (std::uint64_t part = 0U; part < 4U; ++part) {
                        builder_.CreateStore(k(0U), cur_at(add(slot, part)));
                    }
                    set_cur(off_nt, sub(used, k(1U)));
                });
                set_cur(0U, k(pc + 1U));
                goto_pc(pc + 1U);
                break;
            }
            case semantic::sva::Op::first_match_begin: {
                auto* id = get(next_group);
                set(next_group, add(id, 1U));
                auto* used = cur_word(off_ng);
                builder_.CreateStore(id, cur_at(add(used, off_ng + 1U)));
                set_cur(off_ng, add(used, 1U));
                set_cur(0U, k(pc + 1U));
                goto_pc(pc + 1U);
                break;
            }
            case semantic::sva::Op::first_match_end: {
                // The earliest match ends the group: the threads of the group
                // still waiting are dropped at the end of the step.
                settle();
                auto* used = cur_word(off_ng);
                if_then(ne0(used), [&] {
                    auto* slot = add(used, off_ng);
                    auto* id = builder_.CreateLoad(i64_, cur_at(slot));
                    scratch_push(3U, [&](const std::uint64_t word) -> llvm::Value* {
                        return word == 0U ? id : k(0U);
                    });
                    builder_.CreateStore(k(0U), cur_at(slot));
                    set_cur(off_ng, sub(used, k(1U)));
                });
                set_cur(0U, k(pc + 1U));
                goto_pc(pc + 1U);
                break;
            }
            case semantic::sva::Op::join_begin: {
                // `and` (a == 0) or `intersect` (a == 1): the join keeps the
                // thread as its continuation (at c); the right operand runs
                // from b with a reference to side 1, the left one on.
                auto* id = get(next_join);
                set(next_join, add(id, 1U));
                scratch_push(4U,
                    [&](const std::uint64_t word) {
                        return word == 0U ? k(step.c) : cur_word(word);
                    },
                    std::array<llvm::Value*, 5> { id, k(step.a), k(0U), k(0U), k(1U) });
                auto* used = cur_word(off_jr);
                auto* slot = add(mul(used, 2U), off_jr + 1U);
                copy_cur(tmp);
                builder_.CreateStore(k(step.b), element(tmp, 0U));
                builder_.CreateStore(id, builder_.CreateInBoundsGEP(
                    tmp->getAllocatedType(), tmp, { k(0U), slot }));
                builder_.CreateStore(k(1U), builder_.CreateInBoundsGEP(
                    tmp->getAllocatedType(), tmp, { k(0U), add(slot, 1U) }));
                builder_.CreateStore(add(used, 1U), element(tmp, off_jr));
                scratch_push(0U, [&](const std::uint64_t word) {
                    return builder_.CreateLoad(i64_, element(tmp, word));
                });
                builder_.CreateStore(id, cur_at(slot));
                builder_.CreateStore(k(0U), cur_at(add(slot, 1U)));
                set_cur(off_jr, add(used, 1U));
                set_cur(0U, k(pc + 1U));
                goto_pc(pc + 1U);
                break;
            }
            case semantic::sva::Op::join_end: {
                // The operand ended at this tick: its end joins the side's
                // set, and the continuation runs when the join pairs (`and`:
                // the other side ended at or before now; `intersect`: at now).
                settle();
                auto* used = cur_word(off_jr);
                auto* has_reference = block("join_reference");
                builder_.CreateCondBr(ne0(used), has_reference, loop);
                builder_.SetInsertPoint(has_reference);
                auto* last = add(mul(sub(used, k(1U)), 2U), off_jr + 1U);
                auto* id = builder_.CreateLoad(i64_, cur_at(last));
                auto* side = builder_.CreateLoad(i64_, cur_at(add(last, 1U)));
                auto* join = find_join(id);
                auto* exists = block("join_exists");
                builder_.CreateCondBr(builder_.CreateICmpNE(join, ks(-1)), exists, loop);
                builder_.SetInsertPoint(exists);
                if (local_count != 0U) {
                    join_end_locals(step, join, id, side);
                    break;
                }
                if_then(builder_.CreateICmpEQ(ends_has(id, side, now), k(0U)), [&] {
                    scratch_push(5U,
                        [&](const std::uint64_t word) -> llvm::Value* {
                            return word == 0U ? now : k(0U);
                        },
                        std::array<llvm::Value*, 5> { id, side, nullptr, nullptr, nullptr });
                });
                auto* other = builder_.CreateXor(side, k(1U));
                auto* kind = rd(extra_at(join, 1U));
                auto* earliest = ends_earliest(id, other);
                auto* other_count = ends_count(id, other);
                auto* paired = builder_.CreateSelect(builder_.CreateICmpEQ(kind, k(0U)),
                    builder_.CreateAnd(ne0(other_count), builder_.CreateICmpSLE(earliest, now)),
                    ne0(ends_has(id, other, now)));
                if_then(paired, [&] {
                    scratch_push(0U, [&](const std::uint64_t word) -> llvm::Value* {
                        return word == 4U || word == 5U
                            ? add(now, 1U)
                            : rd(add(add(scratch_entry(join), 1U), word));
                    });
                });
                builder_.CreateBr(loop);
                break;
            }
            case semantic::sva::Op::clock: {
                // The operand before ended at this tick; the rest starts on
                // the clock's first tick strictly after this time step
                // (`##1`) or at or after it (`##0`) (16.13.1).
                const bool inclusive = step.lo == 0;
                set_cur(1U, k(step.a));
                set_cur(0U, k(pc + 1U));
                auto* wait = block("clock_wait");
                if (inclusive) {
                    auto* hit = block("clock_now");
                    builder_.CreateCondBr(
                        builder_.CreateICmpEQ(clock_word(1U, k(step.a)), time_now), hit, wait);
                    builder_.SetInsertPoint(hit);
                    auto* ticks = clock_word(0U, k(step.a));
                    set_cur(4U, ticks);
                    set_cur(5U, ticks);
                    set(now_slot, ticks);
                    goto_pc(pc + 1U);
                } else {
                    builder_.CreateBr(wait);
                }
                builder_.SetInsertPoint(wait);
                set_cur(2U, k(inclusive ? 3U : 1U));
                set_cur(3U, time_now);
                keep(cur);
                builder_.CreateBr(loop);
                break;
            }
            }
        }
        now = entry_now;

        builder_.SetInsertPoint(finish);
        auto* final_count = var("final_threads");
        set(final_count, get(out_count));
        if (extended) {
            // Matcher::step's end: the kept threads of a matched first_match
            // group are dropped (tag 6), then collect_joins prunes the joins
            // no thread can reach and the threads of the pruned ones; the
            // rest is encoded (Matcher::encode).
            auto* index = var("kept_thread");
            for_count(index, get(queue_tail), [&] {
                auto* is_kept = builder_.CreateICmpEQ(rd(scratch_entry(get(index))), k(2U));
                if_then(is_kept, [&] {
                    auto* dropped = var("dropped");
                    auto* groups = rd(add(scratch_entry(get(index)), off_ng + 1U));
                    auto* group = var("group");
                    for_count(group, groups, [&] {
                        auto* id = rd(add(add(scratch_entry(get(index)), off_ng + 2U), get(group)));
                        auto* matched_index = var("matched_group");
                        for_count(matched_index, get(queue_tail), [&] {
                            auto* other = scratch_entry(get(matched_index));
                            auto* same = builder_.CreateAnd(
                                builder_.CreateICmpEQ(rd(other), k(3U)),
                                builder_.CreateICmpEQ(rd(add(other, 1U)), id));
                            if_then(same, [&] { set(dropped, k(1U)); });
                        });
                    });
                    if_then(ne0(get(dropped)), [&] { wr(scratch_entry(get(index)), k(6U)); });
                });
            });
            if (has_joins) {
                // collect_joins: a side is live when a kept thread refers to
                // it; a join is productive when that, or the ends already
                // seen, can still pair it; a productive join's continuation
                // keeps its own references live.
                const auto mark = [&](llvm::Value* entry_index, auto& changed) {
                    auto* refs = rd(add(scratch_entry(entry_index), off_jr + 1U));
                    auto* ref = var("mark_ref");
                    for_count(ref, refs, [&] {
                        auto* base = add(scratch_entry(entry_index), off_jr + 2U);
                        auto* id = rd(add(base, mul(get(ref), 2U)));
                        auto* side = rd(add(base, add(mul(get(ref), 2U), 1U)));
                        auto* join = find_join(id);
                        if_then(builder_.CreateICmpNE(join, ks(-1)), [&] {
                            auto* live = add(extra_at(join, 2U), side);
                            if_then(builder_.CreateICmpEQ(rd(live), k(0U)), [&] {
                                wr(live, k(1U));
                                set(changed, k(1U));
                            });
                        });
                    });
                };
                const auto productive = [&](llvm::Value* join) -> llvm::Value* {
                    auto* id = rd(extra_at(join, 0U));
                    auto* kind = rd(extra_at(join, 1U));
                    auto* live0 = ne0(rd(extra_at(join, 2U)));
                    auto* live1 = ne0(rd(extra_at(join, 3U)));
                    auto* ends0 = ne0(ends_count(id, k(0U)));
                    auto* ends1 = ne0(ends_count(id, k(1U)));
                    auto* both = builder_.CreateAnd(live0, live1);
                    auto* conjunction = builder_.CreateAnd(
                        builder_.CreateAnd(builder_.CreateOr(live0, live1),
                            builder_.CreateOr(live0, ends0)),
                        builder_.CreateOr(live1, ends1));
                    return builder_.CreateSelect(builder_.CreateICmpEQ(kind, k(0U)),
                        conjunction, both);
                };
                auto* changed = var("collect_changed", 1U);
                auto* mark_index = var("mark_thread");
                for_count(mark_index, get(queue_tail), [&] {
                    if_then(builder_.CreateICmpEQ(rd(scratch_entry(get(mark_index))), k(2U)),
                        [&] { mark(get(mark_index), changed); });
                });
                auto* head = block("collect");
                auto* body = block("collect_pass");
                auto* done = block("collected");
                builder_.CreateBr(head);
                builder_.SetInsertPoint(head);
                builder_.CreateCondBr(ne0(get(changed)), body, done);
                builder_.SetInsertPoint(body);
                set(changed, k(0U));
                auto* join_index = var("collect_join");
                for_count(join_index, get(queue_tail), [&] {
                    auto* is_join = builder_.CreateICmpEQ(
                        rd(scratch_entry(get(join_index))), k(4U));
                    if_then(is_join, [&] {
                        if_then(productive(get(join_index)), [&] {
                            mark(get(join_index), changed);
                        });
                    });
                });
                builder_.CreateBr(head);
                builder_.SetInsertPoint(done);
                auto* alive_index = var("alive_join");
                for_count(alive_index, get(queue_tail), [&] {
                    if_then(builder_.CreateICmpEQ(
                                rd(scratch_entry(get(alive_index))), k(4U)),
                        [&] {
                            wr(extra_at(get(alive_index), 4U),
                                builder_.CreateZExt(productive(get(alive_index)), i64_));
                        });
                });
                // The threads that refer to a pruned join do not survive.
                auto* thread_index = var("pruned_thread");
                for_count(thread_index, get(queue_tail), [&] {
                    if_then(builder_.CreateICmpEQ(
                                rd(scratch_entry(get(thread_index))), k(2U)),
                        [&] {
                            auto* lost = var("lost");
                            auto* refs = rd(add(scratch_entry(get(thread_index)), off_jr + 1U));
                            auto* ref = var("pruned_ref");
                            for_count(ref, refs, [&] {
                                auto* id = rd(add(add(scratch_entry(get(thread_index)),
                                                       off_jr + 2U),
                                    mul(get(ref), 2U)));
                                auto* join = find_join(id);
                                auto* missing = builder_.CreateICmpEQ(join, ks(-1));
                                auto* join_at = builder_.CreateSelect(missing, k(0U), join);
                                auto* dead = builder_.CreateOr(missing,
                                    builder_.CreateICmpEQ(rd(extra_at(join_at, 4U)), k(0U)));
                                if_then(dead, [&] { set(lost, k(1U)); });
                            });
                            if_then(ne0(get(lost)), [&] {
                                wr(scratch_entry(get(thread_index)), k(6U));
                            });
                        });
                });
            }
            // Matcher::encode_thread of the thread whose words follow the tag
            // of scratch entry `entry_index`.
            const auto encode_thread = [&](llvm::Value* entry_index) {
                reserve_alt(thread_words);
                auto* at = add(scratch_entry(entry_index), 1U);
                auto* position = rd(l::h_heap_alt_used);
                for (std::uint64_t word = 0U; word < off_nt; ++word) {
                    alt_put(add(position, word), rd(add(at, word)));
                }
                auto* used = rd(add(at, off_nt));
                alt_put(add(position, off_nt), used);
                auto* entry_slot = var("encode_entry");
                for_count(entry_slot, used, [&] {
                    for (std::uint64_t part = 0U; part < 4U; ++part) {
                        auto* slot = add(mul(get(entry_slot), 4U), off_nt + 1U + part);
                        alt_put(add(position, slot), rd(add(at, slot)));
                    }
                });
                auto* groups_at = add(add(position, off_nt + 1U), mul(used, 4U));
                auto* group_count = rd(add(at, off_ng));
                alt_put(groups_at, group_count);
                auto* group_slot = var("encode_group");
                for_count(group_slot, group_count, [&] {
                    alt_put(add(add(groups_at, 1U), get(group_slot)),
                        rd(add(add(at, off_ng + 1U), get(group_slot))));
                });
                auto* refs_at = add(add(groups_at, group_count), 1U);
                auto* ref_count = rd(add(at, off_jr));
                alt_put(refs_at, ref_count);
                auto* ref_slot = var("encode_ref");
                for_count(ref_slot, mul(ref_count, 2U), [&] {
                    alt_put(add(add(refs_at, 1U), get(ref_slot)),
                        rd(add(add(at, off_jr + 1U), get(ref_slot))));
                });
                wr(l::h_heap_alt_used, add(add(refs_at, 1U), mul(ref_count, 2U)));
            };
            set(final_count, k(0U));
            auto* encode_index = var("encode_thread");
            for_count(encode_index, get(queue_tail), [&] {
                if_then(builder_.CreateICmpEQ(rd(scratch_entry(get(encode_index))), k(2U)), [&] {
                    encode_thread(get(encode_index));
                    set(final_count, add(get(final_count), 1U));
                });
            });
            // The ends of `side` of join `id` with locals, as a std::set of
            // [tick, valuation] (Matcher::encode): ascending, lexicographic.
            const auto encode_ends_locals = [&](llvm::Value* id, const std::uint64_t side) {
                const std::uint64_t width = 1U + local_count;
                auto* count = ends_count(id, k(side));
                reserve_alt(add(mul(count, width), 1U));
                auto* ends_at = rd(l::h_heap_alt_used);
                alt_put(ends_at, count);
                auto* last = array("end_last", width);
                auto* have_last = var("end_have_last");
                auto* ordinal = var("end_ordinal");
                for_count(ordinal, count, [&] {
                    auto* best = var("end_best", ~std::uint64_t { 0 });
                    auto* scan = var("end_scan");
                    for_count(scan, get(queue_tail), [&] {
                        auto* entry_at = scratch_entry(get(scan));
                        auto* same = builder_.CreateAnd(
                            builder_.CreateAnd(builder_.CreateICmpEQ(rd(entry_at), k(5U)),
                                builder_.CreateICmpEQ(rd(extra_at(get(scan), 0U)), id)),
                            builder_.CreateICmpEQ(rd(extra_at(get(scan), 1U)), k(side)));
                        if_then(same, [&] {
                            auto* entry = add(entry_at, 1U);
                            const auto mine = [&](const std::uint64_t word) -> llvm::Value* {
                                return rd(add(entry, word));
                            };
                            const auto previous = [&](const std::uint64_t word) -> llvm::Value* {
                                return builder_.CreateLoad(i64_, element(last, word));
                            };
                            auto* after = builder_.CreateOr(
                                builder_.CreateICmpEQ(get(have_last), k(0U)),
                                precedes(previous, mine, width));
                            auto* has_best = builder_.CreateICmpNE(get(best), ks(-1));
                            auto* best_entry = add(scratch_entry(
                                builder_.CreateSelect(has_best, get(best), k(0U))), 1U);
                            const auto chosen = [&](const std::uint64_t word) -> llvm::Value* {
                                return rd(add(best_entry, word));
                            };
                            auto* better = builder_.CreateOr(builder_.CreateNot(has_best),
                                precedes(mine, chosen, width));
                            if_then(builder_.CreateAnd(after, better),
                                [&] { set(best, get(scan)); });
                        });
                    });
                    auto* best_entry = add(scratch_entry(get(best)), 1U);
                    auto* first = add(add(ends_at, 1U), mul(get(ordinal), width));
                    for (std::uint64_t word = 0U; word < width; ++word) {
                        auto* value = rd(add(best_entry, word));
                        alt_put(add(first, word), value);
                        builder_.CreateStore(value, element(last, word));
                    }
                    set(have_last, k(1U));
                });
                wr(l::h_heap_alt_used, add(add(ends_at, mul(count, width)), 1U));
            };
            if (has_joins) {
                // The joins that survive, in the order of their ids: id, kind,
                // the continuation thread, then each side's end ticks in
                // ascending order.
                auto* alive_count = var("alive_joins");
                auto* count_index = var("count_join");
                for_count(count_index, get(queue_tail), [&] {
                    auto* is_alive = builder_.CreateAnd(
                        builder_.CreateICmpEQ(rd(scratch_entry(get(count_index))), k(4U)),
                        ne0(rd(extra_at(get(count_index), 4U))));
                    if_then(is_alive, [&] { set(alive_count, add(get(alive_count), 1U)); });
                });
                reserve_alt(1U);
                auto* joins_at = rd(l::h_heap_alt_used);
                alt_put(joins_at, get(alive_count));
                wr(l::h_heap_alt_used, add(joins_at, 1U));
                auto* emit_index = var("emit_join");
                for_count(emit_index, get(queue_tail), [&] {
                    auto* is_alive = builder_.CreateAnd(
                        builder_.CreateICmpEQ(rd(scratch_entry(get(emit_index))), k(4U)),
                        ne0(rd(extra_at(get(emit_index), 4U))));
                    if_then(is_alive, [&] {
                        auto* id = rd(extra_at(get(emit_index), 0U));
                        reserve_alt(2U);
                        auto* head_at = rd(l::h_heap_alt_used);
                        alt_put(head_at, id);
                        alt_put(add(head_at, 1U), rd(extra_at(get(emit_index), 1U)));
                        wr(l::h_heap_alt_used, add(head_at, 2U));
                        encode_thread(get(emit_index));
                        for (std::uint64_t side = 0U; side < 2U; ++side) {
                            if (local_count != 0U) {
                                encode_ends_locals(id, side);
                                continue;
                            }
                            auto* count = ends_count(id, k(side));
                            reserve_alt(add(count, 1U));
                            auto* ends_at = rd(l::h_heap_alt_used);
                            alt_put(ends_at, count);
                            auto* last = var("last_end", std::uint64_t { 1 } << 63U);
                            auto* ordinal = var("end_ordinal");
                            for_count(ordinal, count, [&] {
                                auto* best = var("best_end", static_cast<std::uint64_t>(unbounded));
                                auto* scan = var("end_scan");
                                for_count(scan, get(queue_tail), [&] {
                                    auto* entry_at = scratch_entry(get(scan));
                                    auto* same = builder_.CreateAnd(
                                        builder_.CreateAnd(
                                            builder_.CreateICmpEQ(rd(entry_at), k(5U)),
                                            builder_.CreateICmpEQ(
                                                rd(extra_at(get(scan), 0U)), id)),
                                        builder_.CreateICmpEQ(
                                            rd(extra_at(get(scan), 1U)), k(side)));
                                    if_then(same, [&] {
                                        auto* value = rd(add(entry_at, 1U));
                                        auto* later = builder_.CreateAnd(
                                            builder_.CreateICmpSGT(value, get(last)),
                                            builder_.CreateICmpSLT(value, get(best)));
                                        if_then(later, [&] { set(best, value); });
                                    });
                                });
                                alt_put(add(add(ends_at, 1U), get(ordinal)), get(best));
                                set(last, get(best));
                            });
                            wr(l::h_heap_alt_used, add(add(ends_at, count), 1U));
                        }
                    });
                });
            }
        }
        alt_put(get(record_start), get(next_join));
        alt_put(add(get(record_start), 1U), get(next_group));
        alt_put(add(get(record_start), 4U), get(final_count));
        alt_put(add(get(record_start), 2U), get(fail_line));
        alt_put(add(get(record_start), 3U), get(fail_column));
        if (!has_joins) {
            reserve_alt(1U);
            auto* tail = rd(l::h_heap_alt_used);
            alt_put(tail, k(0U));
            wr(l::h_heap_alt_used, add(tail, 1U));
        }
        if (with_instances) {
            // Matcher::report_evaluations, in the order the evaluations
            // began, over the threads the step kept; the record's last
            // words are the evaluations that live on.
            std::vector<std::pair<std::uint32_t, std::uint32_t>> bounds;
            for (const auto& step : code) {
                if (step.op == semantic::sva::Op::instance_begin) {
                    bounds.emplace_back(step.a, step.b);
                }
            }
            auto* evaluations = var("evaluations_kept");
            auto* index = var("evaluation_report");
            for_count(index, get(queue_tail), [&] {
                // The entry's place is read again after an event, whose
                // ring may grow the block.
                const auto at_entry = [&] { return scratch_entry(get(index)); };
                if_then(builder_.CreateICmpEQ(rd(at_entry()), k(8U)), [&] {
                    auto* instance = rd(add(at_entry(), 1U));
                    auto* tag = rd(add(at_entry(), 2U));
                    auto* clock = rd(add(at_entry(), 3U));
                    auto* flags_in = rd(add(at_entry(), 4U));
                    auto* watched = instance_watched(instance);
                    auto* matched_now = ne0(builder_.CreateAnd(flags_in, k(4U)));
                    auto* flags = var("evaluation_flags");
                    set(flags, builder_.CreateAnd(flags_in, k(3U)));
                    llvm::Value* tick = now;
                    if (multi) {
                        tick = clock_word(0U, clock);
                    }
                    auto* starts = builder_.CreateAnd(
                        builder_.CreateICmpEQ(builder_.CreateAnd(get(flags), k(1U)), k(0U)),
                        builder_.CreateOr(matched_now,
                            builder_.CreateICmpSGE(tick, sub(tag, k(1U)))));
                    if_then(starts, [&] {
                        set(flags, builder_.CreateOr(get(flags), k(1U)));
                        if_then(watched, [&] { note_instance(k(0U), instance); });
                    });
                    if_then(matched_now, [&] {
                        set(flags, builder_.CreateOr(get(flags), k(2U)));
                        if_then(watched, [&] { note_instance(k(1U), instance); });
                    });
                    // The instance's counter in a kept thread.
                    llvm::Value* slot = k(0U);
                    for (const auto& [site, counter] : bounds) {
                        slot = builder_.CreateSelect(builder_.CreateICmpEQ(instance, k(site)),
                            k(counter), slot);
                    }
                    auto* alive = var("evaluation_alive");
                    auto* thread = var("evaluation_thread");
                    if (extended) {
                        for_count(thread, get(queue_tail), [&] {
                            auto* other = scratch_entry(get(thread));
                            if_then(builder_.CreateAnd(builder_.CreateICmpEQ(rd(other), k(2U)),
                                        builder_.CreateICmpEQ(rd(add(add(other, 8U), slot)), tag)),
                                [&] { set(alive, k(1U)); });
                        });
                    } else {
                        for_count(thread, get(out_count), [&] {
                            auto* first = add(get(thread_base), mul(get(thread), thread_words));
                            if_then(builder_.CreateICmpEQ(
                                        rd(alt_index(add(add(first, 7U), slot))), tag),
                                [&] { set(alive, k(1U)); });
                        });
                    }
                    if_else(ne0(get(alive)), [&] {
                        wr(add(at_entry(), 4U), get(flags));
                        set(evaluations, add(get(evaluations), 1U));
                    }, [&] {
                        if_then(builder_.CreateAnd(watched,
                                    builder_.CreateICmpEQ(get(flags), k(1U))),
                            [&] { note_instance(k(2U), instance); });
                        wr(at_entry(), k(9U));
                    });
                });
            });
            reserve_alt(add(mul(get(evaluations), 4U), 1U));
            auto* tail = rd(l::h_heap_alt_used);
            alt_put(tail, get(evaluations));
            auto* written = var("evaluations_written");
            auto* entry_scan = var("evaluation_encode");
            for_count(entry_scan, get(queue_tail), [&] {
                auto* at_entry = scratch_entry(get(entry_scan));
                if_then(builder_.CreateICmpEQ(rd(at_entry), k(8U)), [&] {
                    auto* first = add(add(tail, 1U), mul(get(written), 4U));
                    for (std::uint64_t word = 0U; word < 4U; ++word) {
                        alt_put(add(first, word), rd(add(at_entry, word + 1U)));
                    }
                    set(written, add(get(written), 1U));
                });
            });
            wr(l::h_heap_alt_used, add(add(tail, mul(get(evaluations), 4U)), 1U));
        }
        wr(l::h_scratch_used, k(0U));
        if (local_count != 0U) {
            // The match valuations move to the front of the scratch region,
            // in order, for the caller (which takes them before the region
            // grows again; growth keeps the used words).
            auto* moved = var("match_moved");
            auto* index = var("match_move");
            for_count(index, get(queue_tail), [&] {
                auto* entry_at = scratch_entry(get(index));
                if_then(builder_.CreateICmpEQ(rd(entry_at), k(7U)), [&] {
                    auto* to = add(rd(l::h_scratch_off), mul(get(moved), local_count));
                    for (std::uint64_t word = 0U; word < local_count; ++word) {
                        wr(add(to, word), rd(add(entry_at, 1U + word)));
                    }
                    set(moved, add(get(moved), 1U));
                });
            });
            wr(l::h_scratch_used, mul(get(match_count), local_count));
        } else {
            set(match_count, get(matched));
        }
        builder_.CreateStore(get(fail_line), builder_.CreateConstInBoundsGEP1_64(i64_, env, 4U));
        builder_.CreateStore(get(fail_column), builder_.CreateConstInBoundsGEP1_64(i64_, env, 5U));
        // bit 0 matched, bit 1 dead, bits 2 on the count of match valuations.
        builder_.CreateRet(builder_.CreateOr(builder_.CreateOr(get(matched),
            builder_.CreateShl(builder_.CreateZExt(builder_.CreateICmpEQ(get(final_count), k(0U)), i64_),
                k(1U))), builder_.CreateShl(get(match_count), k(2U))));

        fn_ = saved_fn;
        frame_ = saved_frame;
        registers_ = saved_registers;
        slot_addr_ = saved_slot;
        failure_ = saved_failure;
        env_ = saved_env;
        at_ = saved_at;
        guard_storage_ = saved_guards;
        positions_ = saved_positions;
        builder_.restoreIP(saved_point);
        return matcher;
    }

    // ---- property trees of fixed operands (Instance::step) ----
    //
    // not, and, or, implies, iff, if/else, nexttime, accept_on and reject_on
    // over sequences: one instance per node, so the code of the tree is
    // emitted node by node. An instance's record is its header, its matcher
    // when it is a sequence that has started, and its operands (position,
    // instance) in creation order; a decided instance is its header alone.

    /// Where a new instance's local variables come from (16.10): its
    /// parent's valuation (an array local), a match valuation an
    /// implication keeps at word `heap_word` of the current heap, or none
    /// (zeros: the root).
    struct LocalsFrom {
        llvm::Value* pointer;
        llvm::Value* heap_word;
    };

    struct NodeState {
        llvm::AllocaInst* decided { };
        llvm::AllocaInst* holds { };
        llvm::AllocaInst* vacuous { };
        llvm::AllocaInst* line { };
        llvm::AllocaInst* column { };
    };

    [[nodiscard]] static bool tree_node(const semantic::sva::PropertyKind kind) noexcept
    {
        switch (kind) {
        case semantic::sva::PropertyKind::negation:
        case semantic::sva::PropertyKind::conjunction:
        case semantic::sva::PropertyKind::disjunction:
        case semantic::sva::PropertyKind::equivalence:
        case semantic::sva::PropertyKind::implies:
        case semantic::sva::PropertyKind::conditional:
        case semantic::sva::PropertyKind::nexttime:
        case semantic::sva::PropertyKind::accept:
        case semantic::sva::PropertyKind::reject:
        case semantic::sva::PropertyKind::vacuous:
        case semantic::sva::PropertyKind::always:
        case semantic::sva::PropertyKind::eventually:
        case semantic::sva::PropertyKind::until:
        case semantic::sva::PropertyKind::implication:
        case semantic::sva::PropertyKind::followed_by:
            return true;
        default:
            return false;
        }
    }

    /// Whether the root keeps the code of its own shape (a sequence, `not` of
    /// a sequence, an implication of a sequence or vacuous consequent) rather
    /// than the property tree's.
    [[nodiscard]] bool plain_root() const
    {
        const auto& root = plan_.properties[plan_.root];
        const auto kind_of = [&](const std::int32_t child) {
            return plan_.properties[static_cast<std::size_t>(child)].kind;
        };
        // The events of property instances (39.4.2) come from the property
        // tree's code, whose nodes are the instances (`cover sequence` has
        // none).
        if (!plan_.every_match
            && std::ranges::any_of(plan_.properties,
                [](const detail::SvaNativeProperty& property) {
                    return !property.instances.empty();
                })) {
            return false;
        }
        if (locals_words() != 0U) {
            // The instances of a plan with local variables carry their
            // valuations, which only the property tree's code keeps; the
            // root of `cover sequence` starts its matcher with zero locals
            // and runs no initialization (Instance::step_every_match).
            return root.kind == semantic::sva::PropertyKind::sequence && plan_.every_match;
        }
        if (multiclocked()) {
            // Multiclocked instances start at points (16.13.3), which only
            // the property tree's code and the matchers follow.
            return root.kind == semantic::sva::PropertyKind::sequence;
        }
        switch (root.kind) {
        case semantic::sva::PropertyKind::sequence:
            return true;
        case semantic::sva::PropertyKind::negation:
            return kind_of(root.child) == semantic::sva::PropertyKind::sequence;
        case semantic::sva::PropertyKind::implication:
        case semantic::sva::PropertyKind::followed_by:
            return kind_of(root.child) == semantic::sva::PropertyKind::sequence
                || kind_of(root.child) == semantic::sva::PropertyKind::vacuous;
        default:
            return false;
        }
    }

    void tree_sequences(const std::uint32_t node, std::vector<std::uint32_t>& out) const
    {
        std::vector<bool> seen(plan_.properties.size());
        const auto walk = [&](const auto& self, const std::uint32_t at) -> void {
            if (seen[at]) {
                return;
            }
            seen[at] = true;
            const auto& property = plan_.properties[at];
            if (property.kind == semantic::sva::PropertyKind::sequence
                || property.kind == semantic::sva::PropertyKind::implication
                || property.kind == semantic::sva::PropertyKind::followed_by) {
                out.push_back(property.sequence);
            }
            for (const auto child : property.children) {
                self(self, static_cast<std::uint32_t>(child));
            }
        };
        walk(walk, node);
    }

    /// The matcher call of `sequence` (see matcher_function); `point` is
    /// the start point flags of a multiclocked instance.
    [[nodiscard]] llvm::Value* call_matcher(const std::uint32_t sequence, llvm::Value* in_off,
        llvm::Value* matcher_start, llvm::Value* point, llvm::Value* locals = nullptr)
    {
        auto* function = matchers_.at(sequence);
        auto* result = builder_.CreateCall(function->getFunctionType(), function,
            { frame_, registers_, slot_addr_, env_, in_off, matcher_start, point,
                locals != nullptr ? locals : llvm::ConstantPointerNull::get(llvm::cast<llvm::PointerType>(ptr_)) });
        check_status();
        return result;
    }

    // ---- multiclocked plans (16.13) ----

    /// The start point flags of an instance record (Instance's at_point and
    /// point_inclusive, flag bits 9 and 10).
    static constexpr std::uint64_t at_point = 512U;
    static constexpr std::uint64_t point_inclusive = 1024U;

    [[nodiscard]] bool multiclocked() const noexcept
    {
        return !plan_.clock_guards.empty();
    }
    /// Word `kind` (0 ticks, 1 time of the last tick, 2 ticked in this
    /// evaluation) of clock `clock` in the block's clock words.
    [[nodiscard]] llvm::Value* clock_state(const std::uint64_t kind, llvm::Value* clock)
    {
        return rd(add(add(rd(runtime::sva::layout::h_clocks_off),
                          kind * plan_.clock_guards.size()),
            clock));
    }
    /// The leading clock of `sequence`: the clock of the property whose
    /// sequence it is (each property compiles its own).
    [[nodiscard]] std::uint32_t sequence_clock(const std::uint32_t sequence) const
    {
        for (const auto& property : plan_.properties) {
            if ((property.kind == semantic::sva::PropertyKind::sequence
                    || property.kind == semantic::sva::PropertyKind::implication
                    || property.kind == semantic::sva::PropertyKind::followed_by)
                && property.sequence == sequence) {
                return property.clock;
            }
        }
        return 0U;
    }

    /// Appends one word to the alternate heap's record.
    void put_word(llvm::Value* value)
    {
        reserve_alt(1U);
        auto* at = rd(runtime::sva::layout::h_heap_alt_used);
        alt_put(at, value);
        wr(runtime::sva::layout::h_heap_alt_used, add(at, 1U));
    }

    /// The end of the input record of `node` at `in` of the current heap
    /// (`in` itself for a node that does not exist yet): a decided instance
    /// is its header, a sequence its matcher, the others their operands.
    [[nodiscard]] llvm::Value* skip_node(const std::uint32_t node, llvm::Value* in,
        llvm::Value* existing)
    {
        if (!recursive_) {
            return skip_node_body(node, in, existing);
        }
        ensure_recursive_functions();
        auto* result = var("skipped_any");
        set(result, in);
        if_then(ne0(existing), [&] {
            set(result, builder_.CreateCall(skip_any_->getFunctionType(), skip_any_,
                { frame_, registers_, slot_addr_, env_, in }));
        });
        return get(result);
    }
    [[nodiscard]] llvm::Value* skip_node_body(const std::uint32_t node, llvm::Value* in,
        llvm::Value* existing)
    {
        const auto& property = plan_.properties[node];
        auto* result = var("skipped");
        set(result, in);
        if_then(ne0(existing), [&] {
            auto* flags = old_word(add(in, 2U));
            set(result, add(in, header_words()));
            if_then(builder_.CreateICmpEQ(builder_.CreateAnd(flags, k(3U)), k(0U)), [&] {
                auto* operands = old_word(add(in, 7U));
                switch (property.kind) {
                case semantic::sva::PropertyKind::sequence: {
                    auto* present = builder_.CreateAnd(builder_.CreateLShr(flags, k(7U)), k(1U));
                    if_then(ne0(present), [&] {
                        set(result, add(add(in, header_words()),
                            matcher_record_length(present, add(in, header_words()), property.sequence)));
                    });
                    break;
                }
                case semantic::sva::PropertyKind::negation:
                case semantic::sva::PropertyKind::nexttime:
                case semantic::sva::PropertyKind::accept:
                case semantic::sva::PropertyKind::reject:
                    if_then(ne0(operands), [&] {
                        set(result, skip_node(static_cast<std::uint32_t>(property.children[0]),
                            add(in, header_words() + 1U), k(1U)));
                    });
                    break;
                case semantic::sva::PropertyKind::conjunction:
                case semantic::sva::PropertyKind::disjunction:
                case semantic::sva::PropertyKind::equivalence:
                case semantic::sva::PropertyKind::implies:
                    if_then(ne0(operands), [&] {
                        auto* first = skip_node(static_cast<std::uint32_t>(property.children[0]),
                            add(in, header_words() + 1U), k(1U));
                        set(result, skip_node(static_cast<std::uint32_t>(property.children[1]),
                            add(first, 1U), k(1U)));
                    });
                    break;
                case semantic::sva::PropertyKind::always:
                case semantic::sva::PropertyKind::eventually: {
                    auto* position = var("skip_list");
                    set(position, add(in, header_words()));
                    auto* index = var("skip_started");
                    for_count(index, old_word(add(in, 8U)), [&] {
                        set(position, skip_node(static_cast<std::uint32_t>(property.children[0]),
                            get(position), k(1U)));
                    });
                    set(result, get(position));
                    break;
                }
                case semantic::sva::PropertyKind::implication:
                case semantic::sva::PropertyKind::followed_by: {
                    auto* present = builder_.CreateAnd(builder_.CreateLShr(flags, k(7U)), k(1U));
                    auto* position = var("skip_list");
                    set(position, builder_.CreateSelect(ne0(present),
                        add(add(in, header_words()), matcher_record_length(present, add(in, header_words()),
                                              property.sequence)),
                        add(in, header_words())));
                    auto* index = var("skip_consequent");
                    for_count(index, old_word(add(in, 8U)), [&] {
                        set(position, skip_node(static_cast<std::uint32_t>(property.children[0]),
                            get(position), k(1U)));
                    });
                    set(result, get(position));
                    break;
                }
                case semantic::sva::PropertyKind::until: {
                    auto* position = var("skip_list");
                    set(position, add(in, header_words()));
                    auto* index = var("skip_until");
                    for_count(index, old_word(add(in, 9U)), [&] {
                        auto* right = skip_node(static_cast<std::uint32_t>(property.children[0]),
                            get(position), k(1U));
                        set(position, skip_node(static_cast<std::uint32_t>(property.children[1]),
                            right, k(1U)));
                    });
                    set(result, get(position));
                    break;
                }
                case semantic::sva::PropertyKind::conditional:
                    if_then(ne0(operands), [&] {
                        // The operand's position word: the chosen branch, or
                        // the else branch of a multiclocked `if` that runs
                        // before its condition is sampled.
                        auto* chosen = old_word(add(in, header_words()));
                        for (std::size_t branch = 0U; branch < property.children.size(); ++branch) {
                            if_then(builder_.CreateICmpEQ(chosen, k(branch)), [&] {
                                set(result, skip_node(
                                    static_cast<std::uint32_t>(property.children[branch]),
                                    add(in, header_words() + 1U), k(1U)));
                            });
                        }
                    });
                    break;
                default:
                    break;
                }
            });
        });
        return get(result);
    }

    /// Instance::step of `node` at tick tick_ for the instance whose input
    /// record is at `in` (`existing` an i64 0 or 1; a new instance starts at
    /// `start`, in a multiclocked plan at the point `start`, `point`). Its
    /// record is appended to the alternate heap (a decided one is its header
    /// alone); the state says whether it decided, and how.
    [[nodiscard]] NodeState emit_node(const std::uint32_t node, llvm::Value* in,
        llvm::Value* existing, llvm::Value* start, llvm::Value* point,
        const LocalsFrom from = LocalsFrom { nullptr, nullptr }, const bool forwardable = true)
    {
        if (!recursive_) {
            return emit_node_body(node, in, existing, start, point, from, nullptr);
        }
        ensure_recursive_functions();
        // The node of an existing record is its first word: a forwarded
        // instance is another node's.
        auto* actual = var("node_actual", node);
        if_then(ne0(existing), [&] { set(actual, old_word(in)); });
        const std::uint64_t local_count = locals_words();
        llvm::Value* from_pointer = llvm::ConstantPointerNull::get(llvm::cast<llvm::PointerType>(ptr_));
        if (local_count != 0U) {
            // A new instance's valuation, read before the block can grow.
            auto* copy = array("node_from", local_count);
            for (std::uint64_t word = 0U; word < local_count; ++word) {
                builder_.CreateStore(k(0U), element(copy, word));
            }
            if_then(builder_.CreateICmpEQ(existing, k(0U)), [&] {
                for (std::uint64_t word = 0U; word < local_count; ++word) {
                    llvm::Value* value = k(0U);
                    if (from.pointer != nullptr) {
                        value = builder_.CreateLoad(i64_,
                            builder_.CreateConstInBoundsGEP1_64(i64_, from.pointer, word));
                    } else if (from.heap_word != nullptr) {
                        value = old_word(add(from.heap_word, word));
                    }
                    builder_.CreateStore(value, element(copy, word));
                }
            });
            from_pointer = builder_.CreateConstInBoundsGEP2_64(copy->getAllocatedType(), copy, 0U, 0U);
        }
        auto* out = array("node_out", 5U);
        builder_.CreateCall(step_any_->getFunctionType(), step_any_,
            { frame_, registers_, slot_addr_, env_, get(actual), in, existing, start, point,
                from_pointer, k(forwardable ? 1U : 0U),
                builder_.CreateConstInBoundsGEP2_64(out->getAllocatedType(), out, 0U, 0U) });
        check_status();
        NodeState state;
        state.decided = var("node_decided");
        state.holds = var("node_holds");
        state.vacuous = var("node_vacuous");
        state.line = var("node_line");
        state.column = var("node_column");
        llvm::AllocaInst* fields[] { state.decided, state.holds, state.vacuous, state.line,
            state.column };
        for (std::uint64_t word = 0U; word < 5U; ++word) {
            set(fields[word], builder_.CreateLoad(i64_, element(out, word)));
        }
        return state;
    }

    /// The functions of a recursive plan: step_any_ (frame, registers,
    /// block slot, env, node, in, existing, start, point, locals of a new
    /// instance, forwardable, out[5]) calls the step function of the node,
    /// and skip_any_ (frame, registers, block slot, env, in) returns the end
    /// of the record at `in`.
    void ensure_recursive_functions()
    {
        if (step_any_ != nullptr) {
            return;
        }
        struct Saved {
            llvm::Function* fn;
            llvm::Value* frame;
            llvm::Value* registers;
            llvm::Value* slot;
            llvm::BasicBlock* failure;
            llvm::Value* env;
            llvm::Value* at;
            llvm::Value* guards;
            llvm::Value* positions;
            llvm::Value* tick;
            llvm::IRBuilderBase::InsertPoint point;
        };
        const Saved saved { fn_, frame_, registers_, slot_addr_, failure_, env_, at_,
            guard_storage_, positions_, tick_, builder_.saveIP() };
        auto* node_type = llvm::FunctionType::get(llvm::Type::getVoidTy(context_),
            { ptr_, ptr_, ptr_, ptr_, i64_, i64_, i64_, i64_, ptr_, i64_, ptr_ }, false);
        auto* any_type = llvm::FunctionType::get(llvm::Type::getVoidTy(context_),
            { ptr_, ptr_, ptr_, ptr_, i64_, i64_, i64_, i64_, i64_, ptr_, i64_, ptr_ }, false);
        auto* skip_type = llvm::FunctionType::get(i64_, { ptr_, ptr_, ptr_, ptr_, i64_ }, false);
        const auto create = [&](llvm::FunctionType* type, const char* stem) {
            auto* function = llvm::Function::Create(type, llvm::Function::InternalLinkage,
                std::string { stem } + std::to_string(next_function_id()), module_);
            function->addFnAttr(llvm::Attribute::NoInline);
            function->addFnAttr(llvm::Attribute::NoUnwind);
            return function;
        };
        step_any_ = create(any_type, "fsim_sk_sva_step_");
        skip_any_ = create(skip_type, "fsim_sk_sva_skip_");
        std::vector<llvm::Function*> nodes;
        for (std::size_t node = 0U; node < plan_.properties.size(); ++node) {
            nodes.push_back(create(node_type, "fsim_sk_sva_node_"));
        }
        // Enters `function`: its context arguments, and a failure block that
        // returns `failed` (void when null).
        const auto enter = [&](llvm::Function* function, llvm::Value* failed) {
            fn_ = function;
            frame_ = fn_->getArg(0);
            registers_ = fn_->getArg(1);
            slot_addr_ = fn_->getArg(2);
            env_ = fn_->getArg(3);
            auto* entry = block("entry");
            failure_ = block("failure");
            builder_.SetInsertPoint(failure_);
            if (failed != nullptr) {
                builder_.CreateRet(failed);
            } else {
                builder_.CreateRetVoid();
            }
            builder_.SetInsertPoint(entry);
            load_site(env_);
            tick_ = builder_.CreateLoad(i64_, builder_.CreateConstInBoundsGEP1_64(i64_, env_, 0U));
        };
        // step_any_: the node's function.
        enter(step_any_, nullptr);
        {
            auto* done = block("step_done");
            auto* dispatch = builder_.CreateSwitch(step_any_->getArg(4), done,
                static_cast<unsigned>(nodes.size()));
            for (std::size_t node = 0U; node < nodes.size(); ++node) {
                auto* here = block("step_node");
                dispatch->addCase(llvm::cast<llvm::ConstantInt>(k(node)), here);
                builder_.SetInsertPoint(here);
                std::vector<llvm::Value*> arguments;
                for (unsigned index = 0U; index < 4U; ++index) {
                    arguments.push_back(step_any_->getArg(index));
                }
                for (unsigned index = 5U; index < 12U; ++index) {
                    arguments.push_back(step_any_->getArg(index));
                }
                builder_.CreateCall(node_type, nodes[node], arguments);
                builder_.CreateBr(done);
            }
            builder_.SetInsertPoint(done);
            builder_.CreateRetVoid();
        }
        // skip_any_: the end of the record of its node.
        enter(skip_any_, skip_any_->getArg(4));
        {
            auto* in = skip_any_->getArg(4);
            auto* done = block("skip_done");
            auto* dispatch = builder_.CreateSwitch(old_word(in), done,
                static_cast<unsigned>(nodes.size()));
            for (std::size_t node = 0U; node < nodes.size(); ++node) {
                auto* here = block("skip_node");
                dispatch->addCase(llvm::cast<llvm::ConstantInt>(k(node)), here);
                builder_.SetInsertPoint(here);
                builder_.CreateRet(skip_node_body(static_cast<std::uint32_t>(node), in, k(1U)));
            }
            builder_.SetInsertPoint(done);
            builder_.CreateRet(in);
        }
        // Each node's step (Instance::step, then Instance::forward).
        for (std::size_t node = 0U; node < nodes.size(); ++node) {
            auto* function = nodes[node];
            enter(function, nullptr);
            const LocalsFrom from { locals_words() != 0U ? function->getArg(8) : nullptr, nullptr };
            const auto state = emit_node_body(static_cast<std::uint32_t>(node), function->getArg(4),
                function->getArg(5), function->getArg(6), function->getArg(7), from,
                function->getArg(9));
            auto* out = function->getArg(10);
            llvm::AllocaInst* const fields[] { state.decided, state.holds, state.vacuous,
                state.line, state.column };
            for (std::uint64_t word = 0U; word < 5U; ++word) {
                builder_.CreateStore(builder_.CreateLoad(i64_, fields[word]),
                    builder_.CreateConstInBoundsGEP1_64(i64_, out, word));
            }
            builder_.CreateRetVoid();
        }
        fn_ = saved.fn;
        frame_ = saved.frame;
        registers_ = saved.registers;
        slot_addr_ = saved.slot;
        failure_ = saved.failure;
        env_ = saved.env;
        at_ = saved.at;
        guard_storage_ = saved.guards;
        positions_ = saved.positions;
        tick_ = saved.tick;
        builder_.restoreIP(saved.point);
    }

    /// Instance::step of `node` (emit_node); in a recursive plan
    /// `forwardable` (an i64 0 or 1, else null) lets an undecided instance
    /// whose outcome is now exactly one operand's give way to it
    /// (Instance::forward): the operand's record replaces its own, with the
    /// nonvacuous floor (flag 4096) carried over.
    [[nodiscard]] NodeState emit_node_body(const std::uint32_t node, llvm::Value* in,
        llvm::Value* existing, llvm::Value* start, llvm::Value* point,
        const LocalsFrom from, llvm::Value* forwardable)
    {
        namespace l = runtime::sva::layout;
        const auto& property = plan_.properties[node];
        NodeState state;
        state.decided = var("node_decided");
        state.holds = var("node_holds");
        state.vacuous = var("node_vacuous");
        state.line = var("node_line");
        state.column = var("node_column");
        auto* chosen_bit = var("node_chosen_bit");
        auto* chosen_index = var("node_chosen");
        auto* has_matcher = var("node_matcher");
        auto* operands = var("node_operands");
        auto* listed = var("node_started");
        auto* until_count = var("node_until");
        auto* until_bit = var("node_until_stopped");
        auto* aux_flags = var("node_aux_flags");
        auto* consequent_count = var("node_consequents");
        auto* now = tick_;
        auto* flags_in = guarded_old(existing, add(in, 2U));
        // The operands of an instance that has not stepped yet (a consequent
        // that starts after this tick) do not exist: they are created at its
        // first step (Instance::child).
        auto* operands_existing = builder_.CreateZExt(
            ne0(guarded_old(existing, add(in, 7U))), i64_);
        auto* node_start = builder_.CreateSelect(ne0(existing),
            guarded_old(existing, add(in, 1U)), start);
        // A multiclocked instance (Instance's point): every instance steps
        // at every evaluation; one that counts ticks of its clock aligns to
        // it, which changes its start and clears its point.
        const bool multi = multiclocked();
        auto* node_point = builder_.CreateSelect(ne0(existing),
            builder_.CreateAnd(flags_in, k(at_point | point_inclusive)), point);
        auto* start_now = var("node_start_now");
        set(start_now, node_start);
        auto* point_now = var("node_point_now");
        set(point_now, node_point);
        auto* time = builder_.CreateLoad(i64_, builder_.CreateConstInBoundsGEP1_64(i64_, env_, 1U));
        auto* node_clock = k(property.clock);
        auto* fresh_point = k(at_point | point_inclusive);
        // Instance::forward (a recursive, singly clocked plan): whether the
        // instance gives way to an operand, that operand's record in the
        // alternate heap [from, end) (end 0: the heap's end) and the
        // vacuity floor it gets; the instance's own floor (flag 4096).
        const bool forwards = forwardable != nullptr && !multi;
        auto* forward_ok = forwards ? var("forward_ok") : nullptr;
        auto* forward_from = forwards ? var("forward_from") : nullptr;
        auto* forward_end = forwards ? var("forward_end") : nullptr;
        auto* forward_floor = forwards ? var("forward_floor") : nullptr;
        llvm::Value* nonvacuous_bit = recursive_ ? builder_.CreateAnd(flags_in, k(4096U)) : nullptr;
        // The flags an instance keeps: initialized (2048), and in a
        // recursive plan its vacuity floor (4096).
        const auto kept_flags = [&](llvm::Value* initialized_flag) {
            return nonvacuous_bit != nullptr ? builder_.CreateOr(initialized_flag, nonvacuous_bit)
                                             : initialized_flag;
        };
        // Whether time step `at` reaches the start point.
        const auto reached = [&](llvm::Value* at) {
            auto* inclusive = ne0(builder_.CreateAnd(get(point_now), k(point_inclusive)));
            return builder_.CreateOr(builder_.CreateICmpSGT(at, get(start_now)),
                builder_.CreateAnd(builder_.CreateICmpEQ(at, get(start_now)), inclusive));
        };
        // Instance::clock_tick: 1 when the operator acts at this evaluation.
        const auto clock_tick = [&]() -> llvm::Value* {
            auto* acts = var("node_acts");
            if_else(ne0(get(point_now)), [&] {
                if_then(reached(clock_state(1U, node_clock)), [&] {
                    set(start_now, clock_state(0U, node_clock));
                    set(point_now, k(0U));
                    set(acts, k(1U));
                });
            }, [&] { set(acts, clock_state(2U, node_clock)); });
            return get(acts);
        };
        // The instance's valuation of the locals (Instance::locals_): the
        // record's, or for a new instance its parent's or its match's (read
        // before the block can grow); initialized (flag 2048) once its
        // initialization assignments ran.
        const std::uint64_t local_count = locals_words();
        auto* node_locals = local_count != 0U ? array("node_locals", local_count) : nullptr;
        auto* locals_pointer = node_locals != nullptr
            ? builder_.CreateConstInBoundsGEP2_64(node_locals->getAllocatedType(), node_locals,
                  0U, 0U)
            : nullptr;
        auto* initialized = var("node_initialized");
        set(initialized, builder_.CreateAnd(flags_in, k(2048U)));
        if (local_count != 0U) {
            if_else(ne0(existing), [&] {
                for (std::uint64_t word = 0U; word < local_count; ++word) {
                    builder_.CreateStore(old_word(add(in, 10U + word)), element(node_locals, word));
                }
            }, [&] {
                for (std::uint64_t word = 0U; word < local_count; ++word) {
                    llvm::Value* value = k(0U);
                    if (from.pointer != nullptr) {
                        value = builder_.CreateLoad(i64_,
                            builder_.CreateConstInBoundsGEP1_64(i64_, from.pointer, word));
                    } else if (from.heap_word != nullptr) {
                        value = old_word(add(from.heap_word, word));
                    }
                    builder_.CreateStore(value, element(node_locals, word));
                }
            });
        }
        auto* record = var("node_record");
        reserve_alt(header_words());
        set(record, rd(l::h_heap_alt_used));
        auto* at = get(record);
        alt_put(at, k(node));
        alt_put(add(at, 1U), node_start);
        for (std::uint64_t word = 2U; word < header_words(); ++word) {
            alt_put(add(at, word), k(0U));
        }
        wr(l::h_heap_alt_used, add(at, header_words()));
        auto* verdict = builder_.CreateAnd(flags_in, k(3U));
        auto* own_line = position_word(property_position(node));
        auto* own_column = position_word(property_position(node) + 1U);
        const auto resolve = [&](llvm::Value* holds, llvm::Value* vacuous) {
            set(state.decided, k(1U));
            set(state.holds, holds);
            llvm::Value* result = builder_.CreateAnd(holds, vacuous);
            if (recursive_) {
                // An instance that a nonvacuous operand gave way to is not
                // vacuous (Instance::resolve).
                result = builder_.CreateAnd(result,
                    builder_.CreateZExt(builder_.CreateICmpEQ(nonvacuous_bit, k(0U)), i64_));
            }
            set(state.vacuous, result);
        };
        const auto fail_at = [&](llvm::Value* line, llvm::Value* column) {
            set(state.line, line);
            set(state.column, column);
        };
        const auto child_state = [&](const NodeState& child) {
            fail_at(get(child.line), get(child.column));
            resolve(get(child.holds), get(child.vacuous));
        };
        // One operand: its position word, then its instance.
        const auto operand = [&](const std::uint32_t index, llvm::Value* child_in,
                                 llvm::Value* child_existing, llvm::Value* child_start,
                                 llvm::Value* child_point) {
            put_word(k(index));
            return emit_node(static_cast<std::uint32_t>(property.children[index]), child_in,
                child_existing, child_start, child_point, LocalsFrom { locals_pointer, nullptr });
        };
        // An if/else condition: a sampled guard, or an expression over the
        // instance's locals (Instance::holds_condition).
        const auto condition = [&]() -> llvm::Value* {
            return property.guard_expression ? truth(k(property.guard), locals_pointer)
                                             : known_one_guard(property.guard);
        };
        const auto step = [&] {
            // A watched property instance's evaluation begins at its start
            // tick, or at the evaluation that created it in a multiclocked
            // plan (Instance::step, 39.4.2).
            if (!property.instances.empty()) {
                auto* fresh = builder_.CreateICmpEQ(existing, k(0U));
                auto* begins = multi ? fresh
                                     : builder_.CreateOr(fresh,
                                           builder_.CreateICmpEQ(node_start, now));
                if_then(begins, [&] { note_property_instances(node, k(0U)); });
            }
            // A new instance's initialization assignments, in declaration
            // order, when its evaluation begins (Instance::step, 16.10).
            if (!property.initializers.empty()) {
                if_then(builder_.CreateICmpEQ(get(initialized), k(0U)), [&] {
                    set(initialized, k(2048U));
                    for (const auto initializer : property.initializers) {
                        const auto local = plan_.expression_target[initializer] - 1U;
                        auto* value = array("initial", result_area());
                        evaluate(k(initializer), locals_pointer, value);
                        for (std::uint64_t word = 0U; word < plan_.local_size[local]; ++word) {
                            builder_.CreateStore(builder_.CreateLoad(i64_, element(value, word)),
                                element(node_locals, plan_.local_offset[local] + word));
                        }
                    }
                });
            }
            switch (property.kind) {
            case semantic::sva::PropertyKind::sequence: {
                auto* present = builder_.CreateAnd(builder_.CreateLShr(flags_in, k(7U)), k(1U));
                auto* in_off = builder_.CreateSelect(ne0(present), add(in, header_words()), ks(-1));
                auto* result = call_matcher(property.sequence, in_off, node_start, node_point,
                    locals_pointer);
                set(has_matcher, k(1U));
                auto* matched = builder_.CreateAnd(result, k(1U));
                auto* dead = builder_.CreateAnd(builder_.CreateLShr(result, k(1U)), k(1U));
                auto* env_line = builder_.CreateLoad(i64_,
                    builder_.CreateConstInBoundsGEP1_64(i64_, env_, 4U));
                auto* env_column = builder_.CreateLoad(i64_,
                    builder_.CreateConstInBoundsGEP1_64(i64_, env_, 5U));
                if_else(ne0(matched), [&] {
                    resolve(k(1U), k(0U));
                }, [&] {
                    if_then(ne0(dead), [&] {
                        fail_at(env_line, env_column);
                        resolve(k(0U), k(0U));
                    });
                });
                break;
            }
            case semantic::sva::PropertyKind::vacuous:
                resolve(k(1U), k(1U));
                break;
            case semantic::sva::PropertyKind::negation:
            case semantic::sva::PropertyKind::nexttime: {
                llvm::Value* child_start = node_start;
                llvm::Value* child_point = node_point;
                llvm::Value* present = k(1U);
                if (property.kind == semantic::sva::PropertyKind::nexttime) {
                    // child(0, add(start_, lo)): the operand starts lo ticks on.
                    llvm::Value* offset = ks(property.lo);
                    if (property.lo_slot >= 0) {
                        offset = add(rd(add(rd(l::h_bounds_off),
                                          static_cast<std::uint64_t>(property.lo_slot) + 1U)),
                            static_cast<std::uint64_t>(property.lo));
                    }
                    child_start = add(node_start, offset);
                    if (multi) {
                        // The operand starts at the lo-th tick of the clock
                        // after the one that aligned the operator.
                        auto* acts = clock_tick();
                        auto* due = builder_.CreateAnd(ne0(acts),
                            builder_.CreateICmpSGE(clock_state(0U, node_clock),
                                add(get(start_now), offset)));
                        present = builder_.CreateZExt(
                            builder_.CreateAnd(builder_.CreateICmpEQ(get(point_now), k(0U)),
                                builder_.CreateOr(ne0(operands_existing), due)),
                            i64_);
                        child_start = time;
                        child_point = fresh_point;
                    }
                }
                if_then(ne0(present), [&] {
                    set(operands, k(1U));
                    const auto child = operand(0U, add(in, header_words() + 1U), operands_existing, child_start,
                        child_point);
                    if (forwards && property.kind == semantic::sva::PropertyKind::nexttime
                        && !property.strong) {
                        // A weak nexttime gives way to its operand once the
                        // operand started.
                        set(forward_ok, builder_.CreateZExt(builder_.CreateAnd(
                            builder_.CreateICmpEQ(get(child.decided), k(0U)),
                            builder_.CreateICmpSLE(child_start, now)), i64_));
                        set(forward_from, add(get(record), header_words() + 1U));
                    }
                    if_then(ne0(get(child.decided)), [&] {
                        if (property.kind == semantic::sva::PropertyKind::negation) {
                            // `not p` fails because p held: the property
                            // itself is the failed node.
                            fail_at(own_line, own_column);
                            resolve(builder_.CreateXor(get(child.holds), k(1U)),
                                get(child.vacuous));
                        } else {
                            child_state(child);
                        }
                    });
                });
                break;
            }
            case semantic::sva::PropertyKind::accept:
            case semantic::sva::PropertyKind::reject: {
                const bool accept = property.kind == semantic::sva::PropertyKind::accept;
                llvm::Value* aborts = known_one_guard(property.guard);
                if (multi) {
                    // The abort condition from the start point on; a
                    // synchronous one only at the ticks of its clock.
                    llvm::Value* sampled = reached(time);
                    if (property.synchronous) {
                        sampled = builder_.CreateAnd(sampled,
                            builder_.CreateICmpEQ(clock_state(1U, node_clock), time));
                    }
                    aborts = builder_.CreateAnd(sampled, aborts);
                }
                if_else(aborts, [&] {
                    fail_at(own_line, own_column);
                    resolve(k(accept ? 1U : 0U), k(accept ? 1U : 0U));
                }, [&] {
                    set(operands, k(1U));
                    const auto child = operand(0U, add(in, header_words() + 1U), operands_existing, node_start,
                        node_point);
                    if_then(ne0(get(child.decided)), [&] { child_state(child); });
                });
                break;
            }
            case semantic::sva::PropertyKind::conjunction:
            case semantic::sva::PropertyKind::disjunction:
            case semantic::sva::PropertyKind::equivalence:
            case semantic::sva::PropertyKind::implies: {
                set(operands, k(2U));
                auto* left_word = rd(l::h_heap_alt_used);
                const auto left = operand(0U, add(in, header_words() + 1U), operands_existing, node_start,
                    node_point);
                auto* second = add(skip_node(static_cast<std::uint32_t>(property.children[0]),
                                       add(in, header_words() + 1U), operands_existing),
                    1U);
                auto* right_word = rd(l::h_heap_alt_used);
                const auto right = operand(1U, second, operands_existing, node_start, node_point);
                auto* left_decided = ne0(get(left.decided));
                auto* right_decided = ne0(get(right.decided));
                auto* left_holds = ne0(get(left.holds));
                auto* right_holds = ne0(get(right.holds));
                auto* both = builder_.CreateAnd(left_decided, right_decided);
                switch (property.kind) {
                case semantic::sva::PropertyKind::conjunction: {
                    auto* left_fails = builder_.CreateAnd(left_decided,
                        builder_.CreateNot(left_holds));
                    auto* right_fails = builder_.CreateAnd(right_decided,
                        builder_.CreateNot(right_holds));
                    if_else(builder_.CreateOr(left_fails, right_fails), [&] {
                        fail_at(builder_.CreateSelect(left_fails, get(left.line), get(right.line)),
                            builder_.CreateSelect(left_fails, get(left.column),
                                get(right.column)));
                        resolve(k(0U), k(0U));
                    }, [&] {
                        if_then(both, [&] {
                            resolve(k(1U), builder_.CreateAnd(get(left.vacuous),
                                get(right.vacuous)));
                        });
                    });
                    if (forwards) {
                        // `p and q` once one side held: the other side's
                        // outcome, nonvacuous if the held side was.
                        auto* use_right = builder_.CreateAnd(builder_.CreateAnd(left_decided, left_holds),
                            builder_.CreateNot(right_decided));
                        auto* use_left = builder_.CreateAnd(builder_.CreateAnd(right_decided, right_holds),
                            builder_.CreateNot(left_decided));
                        set(forward_ok, builder_.CreateZExt(builder_.CreateOr(use_right, use_left), i64_));
                        set(forward_from, builder_.CreateSelect(use_right, add(right_word, 1U),
                            add(left_word, 1U)));
                        set(forward_end, builder_.CreateSelect(use_right, k(0U), right_word));
                        set(forward_floor, builder_.CreateSelect(use_right,
                            builder_.CreateXor(get(left.vacuous), k(1U)),
                            builder_.CreateXor(get(right.vacuous), k(1U))));
                    }
                    break;
                }
                case semantic::sva::PropertyKind::disjunction: {
                    auto* left_ok = builder_.CreateAnd(left_decided, left_holds);
                    auto* right_ok = builder_.CreateAnd(right_decided, right_holds);
                    if_else(builder_.CreateOr(left_ok, right_ok), [&] {
                        auto* left_real = builder_.CreateAnd(left_ok,
                            builder_.CreateICmpEQ(get(left.vacuous), k(0U)));
                        auto* right_real = builder_.CreateAnd(right_ok,
                            builder_.CreateICmpEQ(get(right.vacuous), k(0U)));
                        resolve(k(1U), builder_.CreateZExt(
                            builder_.CreateNot(builder_.CreateOr(left_real, right_real)), i64_));
                    }, [&] {
                        if_then(both, [&] {
                            fail_at(get(right.line), get(right.column));
                            resolve(k(0U), k(0U));
                        });
                    });
                    break;
                }
                case semantic::sva::PropertyKind::implies: {
                    auto* left_fails = builder_.CreateAnd(left_decided,
                        builder_.CreateNot(left_holds));
                    auto* right_ok = builder_.CreateAnd(right_decided, right_holds);
                    if_else(left_fails, [&] {
                        resolve(k(1U), k(1U));
                    }, [&] {
                        if_else(right_ok, [&] {
                            resolve(k(1U), get(right.vacuous));
                        }, [&] {
                            if_then(both, [&] {
                                fail_at(get(right.line), get(right.column));
                                resolve(k(0U), k(0U));
                            });
                        });
                    });
                    break;
                }
                default:
                    // iff: decided when both are, true when they agree.
                    if_then(both, [&] {
                        fail_at(own_line, own_column);
                        resolve(builder_.CreateZExt(
                                    builder_.CreateICmpEQ(get(left.holds), get(right.holds)), i64_),
                            k(0U));
                    });
                    break;
                }
                break;
            }
            case semantic::sva::PropertyKind::always:
            case semantic::sva::PropertyKind::eventually: {
                // always / eventually over a window of start ticks
                // (Instance::step_window): a new operand instance starts at
                // each tick of the window; a decided one that does not end the
                // property is dropped.
                const bool always = property.kind == semantic::sva::PropertyKind::always;
                const auto bound = [&](const std::int32_t slot, const std::int64_t offset)
                    -> llvm::Value* {
                    if (slot < 0) {
                        return ks(offset);
                    }
                    return add(rd(add(rd(l::h_bounds_off), static_cast<std::uint64_t>(slot) + 1U)),
                        static_cast<std::uint64_t>(offset));
                };
                const bool open_end = property.hi_slot < 0
                    && property.hi == std::numeric_limits<std::int64_t>::max();
                // A multiclocked window counts ticks of the operator's clock
                // from the one that aligned it; an operand starts at the
                // point of each tick of the window.
                llvm::Value* window_now = now;
                llvm::Value* window_start = node_start;
                llvm::Value* acts = k(1U);
                llvm::Value* aligned = llvm::ConstantInt::getTrue(context_);
                llvm::Value* child_start = now;
                llvm::Value* child_point = k(0U);
                if (multi) {
                    acts = clock_tick();
                    aligned = builder_.CreateICmpEQ(get(point_now), k(0U));
                    window_now = clock_state(0U, node_clock);
                    window_start = get(start_now);
                    child_start = time;
                    child_point = fresh_point;
                }
                auto* first = add(window_start, bound(property.lo_slot, property.lo));
                llvm::Value* last = open_end ? ks(std::numeric_limits<std::int64_t>::max())
                                             : add(window_start, bound(property.hi_slot, property.hi));
                auto* in_window = builder_.CreateAnd(
                    builder_.CreateAnd(aligned, ne0(acts)),
                    builder_.CreateAnd(builder_.CreateICmpSGE(window_now, first),
                        builder_.CreateICmpSLE(window_now, last)));
                auto* count_in = guarded_old(existing, add(in, 8U));
                auto* total = add(count_in, builder_.CreateZExt(in_window, i64_));
                auto* finished = var("window_done");
                auto* position = var("window_position");
                set(position, add(in, header_words()));
                auto* entry = var("window_entry");
                const auto child_node = static_cast<std::uint32_t>(property.children[0]);
                for_count(entry, total, [&] {
                    if_then(builder_.CreateICmpEQ(get(finished), k(0U)), [&] {
                        auto* existing_child = builder_.CreateZExt(
                            builder_.CreateICmpULT(get(entry), count_in), i64_);
                        auto* child_in = get(position);
                        auto* child_record = rd(l::h_heap_alt_used);
                        const auto child = emit_node(child_node, child_in, existing_child,
                            child_start, child_point, LocalsFrom { locals_pointer, nullptr });
                        if_then(ne0(existing_child), [&] {
                            set(position, skip_node(child_node, child_in, k(1U)));
                        });
                        if_else(ne0(get(child.decided)), [&] {
                            if (always) {
                                if_then(builder_.CreateICmpEQ(get(child.holds), k(0U)), [&] {
                                    fail_at(get(child.line), get(child.column));
                                    resolve(k(0U), k(0U));
                                    set(finished, k(1U));
                                });
                            } else {
                                if_then(ne0(get(child.holds)), [&] {
                                    resolve(k(1U), get(child.vacuous));
                                    set(finished, k(1U));
                                });
                            }
                            if_then(builder_.CreateICmpEQ(get(finished), k(0U)), [&] {
                                wr(l::h_heap_alt_used, child_record);
                            });
                        }, [&] {
                            set(listed, add(get(listed), 1U));
                        });
                    });
                });
                if (!open_end) {
                    auto* expired = builder_.CreateAnd(
                        builder_.CreateAnd(aligned, builder_.CreateICmpSGE(window_now, last)),
                        builder_.CreateICmpEQ(get(listed), k(0U)));
                    if_then(builder_.CreateAnd(builder_.CreateICmpEQ(get(finished), k(0U)), expired),
                        [&] {
                            fail_at(own_line, own_column);
                            resolve(k(always ? 1U : 0U), k(0U));
                        });
                }
                break;
            }
            case semantic::sva::PropertyKind::until: {
                // p until q (Instance::step_until): a pair of instances starts
                // at each tick until one ends the property; the pairs are
                // judged in order, and the leading pairs whose left held and
                // right failed are dropped.
                const auto left_node = static_cast<std::uint32_t>(property.children[0]);
                const auto right_node = static_cast<std::uint32_t>(property.children[1]);
                auto* stopped_in = builder_.CreateAnd(builder_.CreateLShr(flags_in, k(6U)), k(1U));
                set(until_bit, builder_.CreateShl(stopped_in, k(6U)));
                auto* count_in = guarded_old(existing, add(in, 9U));
                llvm::Value* fresh_pair = builder_.CreateXor(stopped_in, k(1U));
                // A multiclocked `until` starts a pair at each tick of its
                // clock from the one that aligned it.
                llvm::Value* pair_start = now;
                llvm::Value* pair_point = k(0U);
                if (multi) {
                    auto* acts = clock_tick();
                    auto* aligned = builder_.CreateZExt(
                        builder_.CreateICmpEQ(get(point_now), k(0U)), i64_);
                    fresh_pair = builder_.CreateAnd(fresh_pair,
                        builder_.CreateAnd(aligned, acts));
                    pair_start = time;
                    pair_point = fresh_point;
                }
                auto* total = add(count_in, fresh_pair);
                auto* list_start = add(get(record), header_words());
                auto* position = var("until_position");
                set(position, add(in, header_words()));
                auto* earlier = var("until_earlier", 1U);
                auto* right_pending = var("until_pending");
                auto* judged = var("until_judged");
                auto* returned = var("until_returned");
                auto* pruning = var("until_pruning", 1U);
                auto* pruned = var("until_pruned");
                auto* prune_end = var("until_prune_end");
                set(prune_end, list_start);
                auto* entry = var("until_entry");
                for_count(entry, total, [&] {
                    auto* existing_pair = builder_.CreateZExt(
                        builder_.CreateICmpULT(get(entry), count_in), i64_);
                    auto* left_in = get(position);
                    auto* right_in = skip_node(left_node, left_in, existing_pair);
                    const auto left = emit_node(left_node, left_in, existing_pair, pair_start,
                        pair_point, LocalsFrom { locals_pointer, nullptr }, false);
                    const auto right = emit_node(right_node, right_in, existing_pair, pair_start,
                        pair_point, LocalsFrom { locals_pointer, nullptr }, false);
                    if_then(ne0(existing_pair), [&] {
                        set(position, skip_node(right_node, right_in, k(1U)));
                    });
                    auto* left_decided = ne0(get(left.decided));
                    auto* left_holds = ne0(get(left.holds));
                    auto* right_decided = ne0(get(right.decided));
                    auto* right_holds = ne0(get(right.holds));
                    if_then(builder_.CreateICmpEQ(get(judged), k(0U)), [&] {
                        if_then(builder_.CreateAnd(right_decided, right_holds), [&] {
                            set(until_bit, k(64U));
                            if_then(ne0(get(earlier)), [&] {
                                resolve(k(1U), k(0U));
                                set(judged, k(1U));
                                set(returned, k(1U));
                            });
                        });
                        if_then(builder_.CreateICmpEQ(get(judged), k(0U)), [&] {
                            set(right_pending, builder_.CreateOr(get(right_pending),
                                builder_.CreateZExt(builder_.CreateNot(right_decided), i64_)));
                            if_else(builder_.CreateAnd(left_decided,
                                        builder_.CreateNot(left_holds)), [&] {
                                set(until_bit, k(64U));
                                if_then(builder_.CreateICmpEQ(get(right_pending), k(0U)), [&] {
                                    fail_at(get(left.line), get(left.column));
                                    resolve(k(0U), k(0U));
                                });
                                set(judged, k(1U));
                                set(returned, k(1U));
                            }, [&] {
                                set(earlier, builder_.CreateAnd(get(earlier),
                                    builder_.CreateZExt(left_decided, i64_)));
                            });
                        });
                    });
                    // The leading pairs that decided nothing further.
                    auto* droppable = builder_.CreateAnd(
                        builder_.CreateAnd(left_decided, left_holds),
                        builder_.CreateAnd(right_decided, builder_.CreateNot(right_holds)));
                    if_else(builder_.CreateAnd(ne0(get(pruning)), droppable), [&] {
                        set(pruned, add(get(pruned), 1U));
                        set(prune_end, rd(l::h_heap_alt_used));
                    }, [&] {
                        set(pruning, k(0U));
                    });
                });
                // Without an early return the dropped pairs leave the record.
                auto* drop = builder_.CreateAnd(builder_.CreateICmpEQ(get(returned), k(0U)),
                    ne0(get(pruned)));
                if_then(drop, [&] {
                    auto* removed = sub(get(prune_end), list_start);
                    auto* tail = sub(rd(l::h_heap_alt_used), get(prune_end));
                    auto* word = var("until_shift");
                    for_count(word, tail, [&] {
                        alt_put(add(list_start, get(word)),
                            rd(alt_index(add(get(prune_end), get(word)))));
                    });
                    wr(l::h_heap_alt_used, sub(rd(l::h_heap_alt_used), removed));
                });
                set(until_count, sub(total, builder_.CreateSelect(drop, get(pruned), k(0U))));
                break;
            }
            case semantic::sva::PropertyKind::implication:
            case semantic::sva::PropertyKind::followed_by: {
                // `s |-> p`, `s |=> p`, `s #-# p`, `s #=# p` over any
                // consequent (Instance::step_consequents): one consequent
                // instance per match of the antecedent sequence.
                const bool implication = property.kind
                    == semantic::sva::PropertyKind::implication;
                const auto child_node = static_cast<std::uint32_t>(property.children[0]);
                auto* done_input = builder_.CreateAnd(builder_.CreateLShr(flags_in, k(4U)), k(1U));
                auto* satisfied_input = builder_.CreateAnd(builder_.CreateLShr(flags_in, k(5U)), k(1U));
                auto* matcher_input = builder_.CreateAnd(builder_.CreateLShr(flags_in, k(7U)), k(1U));
                auto* consequents_input = guarded_old(existing, add(in, 4U));
                auto* count_in = guarded_old(existing, add(in, 8U));
                auto* antecedent_done = var("impl_done");
                auto* matched = var("impl_matched");
                auto* satisfied = var("impl_satisfied");
                // The antecedent's match valuations (Matcher::matches), kept
                // at word match_base of the current heap while the new
                // consequents start: one per valuation, with it (16.10).
                auto* match_base = var("impl_match_base");
                set(antecedent_done, done_input);
                set(satisfied, satisfied_input);
                if_then(builder_.CreateICmpEQ(get(antecedent_done), k(0U)), [&] {
                    auto* matcher_start = rd(l::h_heap_alt_used);
                    auto* in_off = builder_.CreateSelect(ne0(matcher_input), add(in, header_words()), ks(-1));
                    auto* result = call_matcher(property.sequence, in_off, node_start, node_point,
                        locals_pointer);
                    if (local_count != 0U) {
                        set(matched, builder_.CreateLShr(result, k(2U)));
                        auto* words = mul(get(matched), local_count);
                        auto* needed = add(rd(l::h_heap_used), words);
                        if_then(builder_.CreateICmpUGT(needed, rd(l::h_heap_cap)), [&] {
                            grow(5U, needed);
                        });
                        set(match_base, rd(l::h_heap_used));
                        auto* word = var("impl_match_word");
                        for_count(word, words, [&] {
                            wr(add(add(rd(l::h_heap_off), get(match_base)), get(word)),
                                rd(add(rd(l::h_scratch_off), get(word))));
                        });
                        wr(l::h_heap_used, add(get(match_base), words));
                        wr(l::h_scratch_used, k(0U));
                    } else {
                        set(matched, builder_.CreateAnd(result, k(1U)));
                    }
                    if_else(ne0(builder_.CreateAnd(builder_.CreateLShr(result, k(1U)), k(1U))), [&] {
                        wr(l::h_heap_alt_used, matcher_start);
                        set(antecedent_done, k(1U));
                    }, [&] {
                        set(has_matcher, k(1U));
                    });
                });
                auto* position = var("impl_position");
                set(position, builder_.CreateSelect(ne0(matcher_input),
                    add(add(in, header_words()), matcher_record_length(matcher_input, add(in, header_words()),
                                          property.sequence)),
                    add(in, header_words())));
                auto* consequents = add(consequents_input, get(matched));
                set(consequent_count, consequents);
                auto* total = add(count_in, get(matched));
                llvm::Value* new_start = property.overlapped ? now : add(now, 1U);
                llvm::Value* new_point = k(0U);
                if (multi) {
                    // A multiclocked consequent starts at the point of the
                    // match: the nearest tick of its clock (`|->`) or the
                    // nearest one strictly after it (`|=>`, 16.13.2).
                    new_start = time;
                    new_point = k(at_point | (property.overlapped ? point_inclusive : 0U));
                }
                auto* nonvacuous = var("impl_nonvacuous");
                auto* finished = var("impl_finished");
                auto* entry = var("impl_entry");
                for_count(entry, total, [&] {
                    if_then(builder_.CreateICmpEQ(get(finished), k(0U)), [&] {
                        auto* existing_child = builder_.CreateZExt(
                            builder_.CreateICmpULT(get(entry), count_in), i64_);
                        auto* child_in = get(position);
                        auto* child_record = rd(l::h_heap_alt_used);
                        LocalsFrom match { nullptr, nullptr };
                        if (local_count != 0U) {
                            match.heap_word = add(get(match_base),
                                mul(sub(get(entry), count_in), local_count));
                        }
                        const auto child = emit_node(child_node, child_in, existing_child, new_start,
                            new_point, match);
                        if_then(ne0(existing_child), [&] {
                            set(position, skip_node(child_node, child_in, k(1U)));
                        });
                        if_else(ne0(get(child.decided)), [&] {
                            if (implication) {
                                if_then(builder_.CreateICmpEQ(get(child.holds), k(0U)), [&] {
                                    fail_at(get(child.line), get(child.column));
                                    resolve(k(0U), k(0U));
                                    set(finished, k(1U));
                                });
                            } else {
                                if_then(ne0(get(child.holds)), [&] {
                                    resolve(k(1U), get(child.vacuous));
                                    set(finished, k(1U));
                                });
                            }
                            if_then(builder_.CreateICmpEQ(get(finished), k(0U)), [&] {
                                set(nonvacuous, builder_.CreateOr(get(nonvacuous),
                                    builder_.CreateXor(get(child.vacuous), k(1U))));
                                wr(l::h_heap_alt_used, child_record);
                            });
                        }, [&] {
                            set(listed, add(get(listed), 1U));
                        });
                    });
                });
                if (local_count != 0U) {
                    wr(l::h_heap_used, sub(rd(l::h_heap_used), mul(get(matched), local_count)));
                }
                if_then(builder_.CreateICmpEQ(get(finished), k(0U)), [&] {
                    set(satisfied, builder_.CreateOr(get(satisfied), get(nonvacuous)));
                    auto* ended = builder_.CreateAnd(ne0(get(antecedent_done)),
                        builder_.CreateICmpEQ(get(listed), k(0U)));
                    if_then(ended, [&] {
                        if (implication) {
                            resolve(k(1U), builder_.CreateZExt(
                                builder_.CreateOr(builder_.CreateICmpEQ(consequents, k(0U)),
                                    builder_.CreateICmpEQ(get(satisfied), k(0U))), i64_));
                        } else {
                            fail_at(own_line, own_column);
                            resolve(k(0U), k(0U));
                        }
                    });
                });
                set(aux_flags, builder_.CreateOr(
                    builder_.CreateShl(get(antecedent_done), k(4U)),
                    builder_.CreateShl(get(satisfied), k(5U))));
                if (forwards && implication) {
                    // `s |-> p` once s can match no more and one consequent
                    // is left: that consequent, nonvacuous if satisfied.
                    set(forward_ok, builder_.CreateZExt(builder_.CreateAnd(
                        builder_.CreateAnd(ne0(get(antecedent_done)),
                            builder_.CreateICmpEQ(get(has_matcher), k(0U))),
                        builder_.CreateICmpEQ(get(listed), k(1U))), i64_));
                    set(forward_from, add(get(record), header_words()));
                    set(forward_floor, get(satisfied));
                }
                break;
            }
            case semantic::sva::PropertyKind::conditional: {
                // The branch is chosen at the first step, by the guard.
                auto* chosen_before = builder_.CreateAnd(builder_.CreateLShr(flags_in, k(8U)), k(1U));
                auto* chosen_input = guarded_old(existing, add(in, 3U));
                set(chosen_index, chosen_input);
                set(chosen_bit, builder_.CreateShl(chosen_before, k(8U)));
                if (multi) {
                    // Instance::step_condition (F.3.4.3.4): the else branch
                    // runs from the start point while the condition waits for
                    // the first tick of the operator's clock; the then branch
                    // starts at that tick, and a true condition drops the
                    // else branch.
                    const bool otherwise = property.children.size() > 1U;
                    if_else(ne0(chosen_before), [&] {
                        for (std::size_t branch = 0U; branch < property.children.size(); ++branch) {
                            if_then(builder_.CreateICmpEQ(get(chosen_index), k(branch)), [&] {
                                set(operands, k(1U));
                                const auto child = operand(static_cast<std::uint32_t>(branch),
                                    add(in, header_words() + 1U), existing, node_start, node_point);
                                if_then(ne0(get(child.decided)), [&] { child_state(child); });
                            });
                        }
                    }, [&] {
                        auto* other_record = var("else_record");
                        std::optional<NodeState> other;
                        if (otherwise) {
                            set(other_record, rd(l::h_heap_alt_used));
                            set(operands, k(1U));
                            other = operand(1U, add(in, header_words() + 1U), operands_existing, node_start,
                                node_point);
                        }
                        auto* acts = clock_tick();
                        if_then(ne0(acts), [&] {
                            if_else(condition(), [&] {
                                if (otherwise) {
                                    wr(l::h_heap_alt_used, get(other_record));
                                }
                                set(chosen_index, k(0U));
                                set(chosen_bit, k(256U));
                                set(operands, k(1U));
                                const auto child = operand(0U, add(in, header_words() + 1U), k(0U), time,
                                    fresh_point);
                                if_then(ne0(get(child.decided)), [&] { child_state(child); });
                            }, [&] {
                                if (!otherwise) {
                                    resolve(k(1U), k(1U));
                                    return;
                                }
                                set(chosen_index, k(1U));
                                set(chosen_bit, k(256U));
                                if_then(ne0(get(other->decided)), [&] { child_state(*other); });
                            });
                        });
                    });
                    break;
                }
                if_then(builder_.CreateICmpEQ(chosen_before, k(0U)), [&] {
                    auto* holds = condition();
                    auto* branch = builder_.CreateSelect(holds, k(0U), k(1U));
                    set(chosen_index, branch);
                    if (property.children.size() < 2U) {
                        // No else: the property holds vacuously.
                        if_else(builder_.CreateICmpUGE(branch, k(property.children.size())), [&] {
                            resolve(k(1U), k(1U));
                        }, [&] {
                            set(chosen_bit, k(256U));
                        });
                    } else {
                        set(chosen_bit, k(256U));
                    }
                });
                for (std::size_t branch = 0U; branch < property.children.size(); ++branch) {
                    auto* here = builder_.CreateAnd(
                        builder_.CreateICmpEQ(get(chosen_index), k(branch)),
                        builder_.CreateICmpEQ(get(state.decided), k(0U)));
                    if_then(here, [&] {
                        set(operands, k(1U));
                        const auto child = operand(static_cast<std::uint32_t>(branch), add(in, header_words() + 1U),
                            builder_.CreateAnd(existing, chosen_before), node_start, node_point);
                        if (forwards) {
                            // The chosen branch's outcome.
                            set(forward_ok, builder_.CreateZExt(
                                builder_.CreateICmpEQ(get(child.decided), k(0U)), i64_));
                            set(forward_from, add(get(record), header_words() + 1U));
                        }
                        if_then(ne0(get(child.decided)), [&] { child_state(child); });
                    });
                }
                break;
            }
            default:
                throw std::logic_error("static kernel assertion plan has an unsupported property");
            }
        };
        // A decided instance is its header; one that has not reached its
        // start waits unchanged (Instance::step's first line).
        auto* is_decided_in = builder_.CreateICmpNE(verdict, k(0U));
        if_else(is_decided_in, [&] {
            set(state.decided, k(1U));
            set(state.holds, builder_.CreateZExt(builder_.CreateICmpEQ(verdict, k(1U)), i64_));
            set(state.vacuous, builder_.CreateAnd(builder_.CreateLShr(flags_in, k(2U)), k(1U)));
            set(state.line, guarded_old(existing, add(in, 5U)));
            set(state.column, guarded_old(existing, add(in, 6U)));
            set(chosen_index, guarded_old(existing, add(in, 3U)));
            set(chosen_bit, builder_.CreateAnd(flags_in, k(256U)));
            set(until_bit, builder_.CreateAnd(flags_in, k(64U)));
            set(aux_flags, builder_.CreateAnd(flags_in, k(48U)));
            set(consequent_count, guarded_old(existing, add(in, 4U)));
        }, [&] {
            if (multi) {
                step();
                return;
            }
            if_then(builder_.CreateICmpSGE(now, node_start), step);
        });
        if (!property.instances.empty()) {
            // The outcome of a watched property instance decided at this
            // evaluation (Instance::step, 39.4.2).
            if_then(builder_.CreateAnd(builder_.CreateNot(is_decided_in),
                        ne0(get(state.decided))),
                [&] {
                    note_property_instances(node,
                        builder_.CreateSelect(ne0(get(state.holds)), k(1U), k(2U)));
                });
        }
        // The record: a decided instance drops its operands and matcher.
        auto* is_decided = ne0(get(state.decided));
        auto* header = get(record);
        // The start and point after an alignment (Instance::clock_tick).
        alt_put(add(header, 1U), get(start_now));
        // The valuation follows the ten header words, decided or not.
        for (std::uint64_t word = 0U; word < local_count; ++word) {
            alt_put(add(header, 10U + word), builder_.CreateLoad(i64_, element(node_locals, word)));
        }
        if_else(is_decided, [&] {
            wr(l::h_heap_alt_used, add(header, header_words()));
            alt_put(add(header, 2U),
                builder_.CreateOr(builder_.CreateOr(builder_.CreateOr(builder_.CreateOr(
                    builder_.CreateSelect(ne0(get(state.holds)), k(1U), k(2U)),
                    builder_.CreateShl(get(state.vacuous), k(2U))),
                    builder_.CreateOr(builder_.CreateOr(get(chosen_bit), get(until_bit)),
                        get(aux_flags))), get(point_now)), kept_flags(get(initialized))));
            alt_put(add(header, 4U), get(consequent_count));
            alt_put(add(header, 3U), get(chosen_index));
            alt_put(add(header, 5U), get(state.line));
            alt_put(add(header, 6U), get(state.column));
        }, [&] {
            alt_put(add(header, 2U),
                builder_.CreateOr(builder_.CreateOr(builder_.CreateOr(get(chosen_bit), get(until_bit)),
                                      get(aux_flags)),
                    builder_.CreateOr(builder_.CreateOr(builder_.CreateShl(get(has_matcher), k(7U)),
                        get(point_now)), kept_flags(get(initialized)))));
            alt_put(add(header, 4U), get(consequent_count));
            alt_put(add(header, 3U), get(chosen_index));
            alt_put(add(header, 7U), get(operands));
            alt_put(add(header, 8U), get(listed));
            alt_put(add(header, 9U), get(until_count));
        });
        if (forwards) {
            // Instance::forward: the operand's record takes the place of
            // this one (it lies after this header, so a forward copy is
            // safe), its floor raised by this instance's.
            auto* gives_way = builder_.CreateAnd(builder_.CreateAnd(ne0(forwardable),
                builder_.CreateICmpEQ(get(state.decided), k(0U))), ne0(get(forward_ok)));
            if_then(gives_way, [&] {
                auto* end = builder_.CreateSelect(ne0(get(forward_end)), get(forward_end),
                    rd(l::h_heap_alt_used));
                auto* length = sub(end, get(forward_from));
                auto* word = var("forward_word");
                for_count(word, length, [&] {
                    alt_put(add(header, get(word)), rd(alt_index(add(get(forward_from), get(word)))));
                });
                wr(l::h_heap_alt_used, add(header, length));
                auto* floor = builder_.CreateOr(ne0(nonvacuous_bit), ne0(get(forward_floor)));
                if_then(floor, [&] {
                    alt_put(add(header, 2U), builder_.CreateOr(rd(alt_index(add(header, 2U))), k(4096U)));
                });
            });
        }
        return state;
    }

    // ---- the directive's tick (Monitor::tick and Instance::step) ----

    /// Removes the pending step requests for `start` (AttemptStorage::
    /// erase_requests); the result is 1 when there was one.
    [[nodiscard]] llvm::Value* erase_requests(llvm::Value* started)
    {
        namespace l = runtime::sva::layout;
        auto* removed = var("removed");
        auto* count = rd(l::h_requests_count);
        if_then(ne0(count), [&] {
            auto* kept = var("requests_kept");
            auto* index = var("request");
            for_count(index, count, [&] {
                auto* rows = rd(l::h_requests_off);
                auto* row = add(rows, mul(get(index), l::request_stride));
                auto* request_start = rd(row);
                if_then(builder_.CreateICmpNE(request_start, started), [&] {
                    auto* target = add(rows, mul(get(kept), l::request_stride));
                    wr(target, request_start);
                    wr(add(target, 1U), rd(add(row, 1U)));
                    set(kept, add(get(kept), 1U));
                });
            });
            wr(l::h_requests_count, get(kept));
            set(removed, builder_.CreateZExt(builder_.CreateICmpNE(get(kept), count), i64_));
        });
        return get(removed);
    }

    /// Drops the step requests of attempts that began before `time`
    /// (AttemptStorage::expire_requests; 39.5.2).
    void expire_requests(llvm::Value* time)
    {
        namespace l = runtime::sva::layout;
        auto* count = rd(l::h_requests_count);
        if_then(ne0(count), [&] {
            auto* kept = var("requests_kept");
            auto* index = var("request");
            for_count(index, count, [&] {
                auto* rows = rd(l::h_requests_off);
                auto* row = add(rows, mul(get(index), l::request_stride));
                auto* request_start = rd(row);
                if_then(builder_.CreateICmpSGE(request_start, time), [&] {
                    auto* target = add(rows, mul(get(kept), l::request_stride));
                    wr(target, request_start);
                    wr(add(target, 1U), rd(add(row, 1U)));
                    set(kept, add(get(kept), 1U));
                });
            });
            wr(l::h_requests_count, get(kept));
        });
    }

    [[nodiscard]] llvm::Function* build_tick(const std::string& name)
    {
        namespace l = runtime::sva::layout;
        const auto& root = plan_.properties[plan_.root];
        const bool implication = root.kind == semantic::sva::PropertyKind::implication;
        fn_ = llvm::Function::Create(automaton_type(context_), llvm::Function::ExternalLinkage,
            name, module_);
        fn_->addFnAttr(llvm::Attribute::NoUnwind);
        fn_->addParamAttr(0, llvm::Attribute::NoAlias);
        fn_->addParamAttr(1, llvm::Attribute::NoAlias);
#if defined(_WIN32)
        fn_->setUWTableKind(llvm::UWTableKind::Async);
#endif
        frame_ = fn_->getArg(0);
        registers_ = fn_->getArg(1);
        at_ = fn_->getArg(2);
        auto* aux = fn_->getArg(3);
        guard_storage_ = fn_->getArg(4);
        auto* start_register = fn_->getArg(5);
        auto* disabled_register = fn_->getArg(6);
        auto* result_register = fn_->getArg(7);
        positions_ = fn_->getArg(8);
        auto* entry = block("entry");
        failure_ = block("failure");
        builder_.SetInsertPoint(failure_);
        builder_.CreateRetVoid();
        builder_.SetInsertPoint(entry);

        // The directive's block: its entry in the kernel's table.
        auto* table = builder_.CreateLoad(ptr_, builder_.CreateConstInBoundsGEP1_64(i8_, frame_, 120U));
        auto* blocks = builder_.CreateLoad(ptr_, table);
        auto* member_base = builder_.CreateLoad(ptr_,
            builder_.CreateConstInBoundsGEP1_64(i8_, table, 8U));
        auto* member = builder_.CreateLoad(i32_,
            builder_.CreateConstInBoundsGEP1_64(i8_, frame_, 32U));
        auto* first = builder_.CreateLoad(i32_, builder_.CreateInBoundsGEP(i32_, member_base, member));
        slot_addr_ = builder_.CreateInBoundsGEP(ptr_, blocks,
            add(builder_.CreateZExt(first, i64_), aux));
        {
            // The monitor is created and bound at the first tick (and again
            // after a restore).
            auto* unbound = builder_.CreateIsNull(builder_.CreateLoad(ptr_, slot_addr_));
            if_then(unbound, [&] {
                auto* ensure_type = llvm::FunctionType::get(ptr_, { ptr_, ptr_, i32_ }, false);
                auto ensure = module_.getOrInsertFunction("fsim_sk_sva_ensure", ensure_type);
                builder_.CreateCall(ensure_type, ensure.getCallee(),
                    { frame_, registers_, at_ });
                check_status();
            });
        }
        if (check_) {
            call_check(0U);
        }
        // A plan with local variables (Monitor::tick): the calls of the tick
        // before ran after it (16.11); the memo keeps the answered values
        // only; and the block's state words are copied to the free end of
        // the current heap, so that a tick that misses a value restores them
        // (snapshot_at; snapshot_live while the copy holds heap words).
        const bool locals_plan = has_expressions();
        const bool calls_plan = std::ranges::any_of(plan_.sequences, [](const auto& sequence) {
            return std::ranges::any_of(sequence.code, [](const auto& step) {
                return step.op == semantic::sva::Op::call;
            });
        });
        const std::uint64_t clock_words = 3U * plan_.clock_guards.size();
        if (locals_plan || calls_plan) {
            wr(l::h_calls_used, k(0U));
            wr(l::h_calls_taken, k(0U));
        }
        auto* snapshot_at = var("snapshot_at");
        auto* snapshot_live = var("snapshot_live");
        if (locals_plan) {
            const std::uint64_t stride = plan_.memo_stride;
            auto* kept_entries = var("memo_kept");
            auto* entry_index = var("memo_compact");
            for_count(entry_index, builder_.CreateUDiv(rd(l::h_memo_used), k(stride)), [&] {
                auto* from = add(rd(l::h_memo_off), mul(get(entry_index), stride));
                if_then(ne0(rd(add(from, l::memo_e_answered))), [&] {
                    auto* to = add(rd(l::h_memo_off), mul(get(kept_entries), stride));
                    for (std::uint64_t word = 0U; word < stride; ++word) {
                        wr(add(to, word), rd(add(from, word)));
                    }
                    set(kept_entries, add(get(kept_entries), 1U));
                });
            });
            wr(l::h_memo_used, mul(get(kept_entries), stride));
            wr(l::h_memo_pending, k(0U));
            auto* size = add(add(mul(rd(l::h_attempts_count), l::attempt_stride),
                                 mul(rd(l::h_requests_count), l::request_stride)),
                l::header_words + clock_words);
            auto* needed = add(rd(l::h_heap_used), size);
            if_then(builder_.CreateICmpUGT(needed, rd(l::h_heap_cap)), [&] { grow(5U, needed); });
            set(snapshot_at, rd(l::h_heap_used));
            auto* to = add(rd(l::h_heap_off), get(snapshot_at));
            for (std::uint64_t word = 0U; word < l::header_words; ++word) {
                wr(add(to, word), rd(k(word)));
            }
            for (std::uint64_t word = 0U; word < clock_words; ++word) {
                wr(add(to, l::header_words + word), rd(add(rd(l::h_clocks_off), word)));
            }
            auto* rows = add(to, l::header_words + clock_words);
            auto* row_word = var("snapshot_row");
            for_count(row_word, mul(rd(l::h_attempts_count), l::attempt_stride), [&] {
                wr(add(rows, get(row_word)), rd(add(rd(l::h_attempts_off), get(row_word))));
            });
            auto* requests = add(rows, mul(rd(l::h_attempts_count), l::attempt_stride));
            auto* request_word = var("snapshot_request");
            for_count(request_word, mul(rd(l::h_requests_count), l::request_stride), [&] {
                wr(add(requests, get(request_word)),
                    rd(add(rd(l::h_requests_off), get(request_word))));
            });
            wr(l::h_heap_used, add(get(snapshot_at), size));
            set(snapshot_live, k(1U));
        }
        auto* env = array("env", 11U);
        const auto env_cell = [&](const std::uint64_t index) {
            return builder_.CreateConstInBoundsGEP2_64(env->getAllocatedType(), env, 0U, index);
        };
        // env[6]: a local-variable expression's value was missing (16.10).
        builder_.CreateStore(k(0U), env_cell(6U));
        // env[8] to env[10]: the site's arguments the matchers and the memo
        // read (load_site).
        builder_.CreateStore(builder_.CreateZExt(at_, i64_), env_cell(8U));
        builder_.CreateStore(guard_storage_, env_cell(9U));
        builder_.CreateStore(builder_.CreatePtrToInt(positions_, i64_), env_cell(10U));
        env_ = env;
        // The valuation a root `cover sequence` matcher starts with: zeros.
        llvm::Value* zero_locals = llvm::ConstantPointerNull::get(llvm::cast<llvm::PointerType>(ptr_));
        if (locals_words() != 0U) {
            auto* zeros = array("zero_locals", locals_words());
            for (std::uint64_t word = 0U; word < locals_words(); ++word) {
                builder_.CreateStore(k(0U), element(zeros, word));
            }
            zero_locals = builder_.CreateConstInBoundsGEP2_64(zeros->getAllocatedType(), zeros,
                0U, 0U);
        }
        auto* time = builder_.CreateLoad(i64_,
            builder_.CreateLoad(ptr_, builder_.CreateConstInBoundsGEP1_64(i8_, table, 40U)));
        auto* start = var("start");
        set(start, builder_.CreateZExt(known_one(start_register, 0U), i64_));
        auto* filtered = builder_.CreateLoad(i32_,
            builder_.CreateConstInBoundsGEP1_64(i8_, frame_, 116U));
        if_then(builder_.CreateAnd(ne0(get(start)), builder_.CreateICmpNE(filtered, k32(0U))), [&] {
            auto* filter_type = llvm::FunctionType::get(i32_, { ptr_, i32_ }, false);
            auto filter = module_.getOrInsertFunction("fsim_sk_sva_filter", filter_type);
            auto* allowed = builder_.CreateCall(filter_type, filter.getCallee(), { frame_, at_ });
            check_status();
            set(start, builder_.CreateZExt(builder_.CreateICmpNE(allowed, k32(0U)), i64_));
        });
        wr(l::h_time, time);
        auto* disabled = known_one(disabled_register, 0U);
        auto* after = block("ticked");
        llvm::Value* tick = nullptr;
        llvm::Value* fresh = nullptr;
        if (plan_.clock_guards.empty()) {
            tick = add(rd(l::h_tick), 1U);
            wr(l::h_tick, tick);
            fresh = get(start);
        } else {
            // Monitor::tick's multiclocked prologue: a clock ticks at most
            // once in a time step (its tick guard stays set for the rest of
            // the step, 15.5.3); the property counts ticks of the leading
            // clock and starts attempts only on them.
            const std::uint64_t clock_count = plan_.clock_guards.size();
            auto* any = var("any_clock");
            for (std::uint64_t clock = 0U; clock < clock_count; ++clock) {
                auto* base = add(rd(l::h_clocks_off), clock);
                auto* ticked = builder_.CreateAnd(
                    known_one_guard(plan_.clock_guards[clock]),
                    builder_.CreateICmpNE(rd(add(base, clock_count)), time));
                wr(add(base, 2U * clock_count), builder_.CreateZExt(ticked, i64_));
                if_then(ticked, [&] {
                    auto* at = add(rd(l::h_clocks_off), clock);
                    wr(at, add(rd(at), 1U));
                    wr(add(at, clock_count), time);
                    set(any, k(1U));
                });
            }
            // Without a tick only the disable condition and the
            // asynchronous aborts apply (16.12, 16.12.14).
            const bool async_abort = std::ranges::any_of(plan_.properties,
                [](const auto& property) {
                    return (property.kind == semantic::sva::PropertyKind::accept
                               || property.kind == semantic::sva::PropertyKind::reject)
                        && !property.synchronous;
                });
            auto* go = block("clocked");
            builder_.CreateCondBr(async_abort
                    ? static_cast<llvm::Value*>(builder_.getTrue())
                    : builder_.CreateOr(ne0(get(any)), disabled),
                go, after);
            builder_.SetInsertPoint(go);
            tick = rd(rd(l::h_clocks_off));
            wr(l::h_tick, tick);
            fresh = builder_.CreateAnd(get(start), rd(add(rd(l::h_clocks_off), 2U * clock_count)));
        }
        auto* starts_bound = builder_.CreateLoad(i32_,
            builder_.CreateConstInBoundsGEP1_64(i8_, frame_, 112U));
        if_then(builder_.CreateAnd(ne0(fresh), builder_.CreateICmpNE(starts_bound, k32(0U))), [&] {
            ring_push(l::h_started_count, l::h_started_cap, l::h_started_head,
                l::h_started_off, 2U, l::started_stride, { time });
        });
        auto* running = block("running");
        auto* stopped = block("disabled");
        builder_.CreateCondBr(disabled, stopped, running);

        // `disable iff` (39.4.2): one disabled outcome for each running
        // attempt and for the one that just started.
        builder_.SetInsertPoint(stopped);
        {
            auto* index = var("row");
            for_count(index, rd(l::h_attempts_count), [&] {
                auto* row = add(rd(l::h_attempts_off), mul(get(index), l::attempt_stride));
                push_outcome(k(4U), rd(add(row, l::a_started)), k(0U), k(0U));
            });
            if_then(ne0(fresh), [&] {
                push_outcome(k(4U), time, k(0U), k(0U));
            });
            wr(l::h_attempts_count, k(0U));
            wr(l::h_heap_used, k(0U));
            wr(l::h_heap_alt_used, k(0U));
            wr(l::h_steps_active, rd(l::h_requests_count));
            set(snapshot_live, k(0U));
            builder_.CreateBr(after);
        }

        builder_.SetInsertPoint(running);
        expire_requests(time);
        auto* existing = var("existing");
        set(existing, rd(l::h_attempts_count));
        if_then(ne0(fresh), [&] {
            // The new attempt's row; its record is written below.
            auto* count = rd(l::h_attempts_count);
            if_then(builder_.CreateICmpEQ(count, rd(l::h_attempts_cap)), [&] {
                grow(0U, add(count, 1U));
            });
            auto* row = add(rd(l::h_attempts_off), mul(count, l::attempt_stride));
            wr(row, time);
            for (std::uint64_t word = 1U; word < l::attempt_stride; ++word) {
                wr(add(row, word), k(0U));
            }
            wr(l::h_attempts_count, add(count, 1U));
        });
        auto* total = add(get(existing), fresh);
        wr(l::h_heap_alt_used, k(0U));
        auto* kept = var("kept");
        auto* stepping_kept = var("stepping_kept");
        auto* index = var("attempt");
        for_count(index, total, [&] {
            auto* row = add(rd(l::h_attempts_off), mul(get(index), l::attempt_stride));
            auto* started = rd(add(row, l::a_started));
            auto* blob = rd(add(row, l::a_blob));
            auto* is_existing = builder_.CreateICmpULT(get(index), get(existing));
            auto* serial = var("serial");
            auto* flags = var("flags");
            set(serial, rd(add(row, l::a_serial)));
            set(flags, rd(add(row, l::a_flags)));
            if_then(builder_.CreateNot(is_existing), [&] {
                auto* next = rd(l::h_next_serial);
                wr(l::h_next_serial, add(next, 1U));
                set(serial, next);
                set(flags, erase_requests(started));
            });
            builder_.CreateStore(builder_.CreateAnd(get(flags), k(1U)), env_cell(2U));
            builder_.CreateStore(started, env_cell(3U));
            builder_.CreateStore(tick, env_cell(0U));
            builder_.CreateStore(time, env_cell(1U));
            env_ = env;
            tick_ = tick;
            auto* existing_flag = builder_.CreateZExt(is_existing, i64_);
            // A multiclocked attempt starts at the point of its time step,
            // inclusive (Monitor::tick); a singly clocked one at its tick.
            const bool multi = multiclocked();
            const std::uint64_t root_point = multi ? at_point | point_inclusive : 0U;
            auto* start_tick = builder_.CreateSelect(is_existing,
                guarded_old(existing_flag, add(blob, 1U)), multi ? time : tick);
            auto* record_start = rd(l::h_heap_alt_used);
            auto* row_next = block("row_next");
            auto* row_keep = block("row_keep");

            const auto call_matcher = [&](const std::uint32_t sequence, llvm::Value* in_off,
                                          llvm::Value* matcher_start,
                                          const std::uint64_t point = 0U) {
                auto* result = builder_.CreateCall(matchers_.at(sequence)->getFunctionType(),
                    matchers_.at(sequence),
                    { frame_, registers_, slot_addr_, env, in_off, matcher_start, k(point),
                        zero_locals });
                check_status();
                return result;
            };
            const auto rewind = [&](llvm::Value* to) { wr(l::h_heap_alt_used, to); };
            // A record header: node, start, flags, chosen, consequents, the
            // failed position, the counts of operands, started instances and
            // until entries (Instance::encode).
            const auto put_header = [&](llvm::Value* at_word, const std::uint32_t node,
                                        llvm::Value* header_start, const std::uint64_t flag_bits,
                                        const std::uint64_t operands) {
                alt_put(at_word, k(node));
                alt_put(add(at_word, 1U), header_start);
                alt_put(add(at_word, 2U), k(flag_bits));
                for (std::uint64_t word = 3U; word < 10U; ++word) {
                    alt_put(add(at_word, word), k(word == 7U ? operands : 0U));
                }
            };
            const auto bit = [&](llvm::Value* value, const std::uint64_t shift) {
                return builder_.CreateAnd(builder_.CreateLShr(value, k(shift)), k(1U));
            };

            const bool tree_root = !plain_root();
            if (tree_root) {
                // The root is a property tree: Instance::step over its nodes,
                // then the attempt's outcome.
                const auto result = emit_node(plan_.root, blob, existing_flag, start_tick,
                    k(root_point), LocalsFrom { nullptr, nullptr }, false);
                auto* ending = block("tree_decided");
                builder_.CreateCondBr(ne0(get(result.decided)), ending, row_keep);
                builder_.SetInsertPoint(ending);
                auto* holds = ne0(get(result.holds));
                push_outcome(builder_.CreateSelect(holds,
                                 builder_.CreateSelect(ne0(get(result.vacuous)), k(3U), k(1U)),
                                 k(2U)),
                    started, builder_.CreateSelect(holds, k(0U), get(result.line)),
                    builder_.CreateSelect(holds, k(0U), get(result.column)));
                rewind(record_start);
                builder_.CreateBr(row_next);
            } else switch (root.kind) {
            case semantic::sva::PropertyKind::sequence: {
                // The header, then the root's (zero) locals.
                const std::uint64_t header = header_words();
                reserve_alt(header);
                put_header(record_start, plan_.root, start_tick, 128U | root_point, 0U);
                for (std::uint64_t word = 10U; word < header; ++word) {
                    alt_put(add(record_start, word), k(0U));
                }
                wr(l::h_heap_alt_used, add(record_start, header));
                auto* in_off = builder_.CreateSelect(is_existing, add(blob, header), ks(-1));
                auto* result = call_matcher(root.sequence, in_off, start_tick, root_point);
                auto* matched = builder_.CreateAnd(result, k(1U));
                auto* dead = builder_.CreateAnd(builder_.CreateLShr(result, k(1U)), k(1U));
                auto* env_line = builder_.CreateLoad(i64_, env_cell(4U));
                auto* env_column = builder_.CreateLoad(i64_, env_cell(5U));
                if (!plan_.every_match) {
                    auto* done_match = block("matched");
                    auto* not_match = block("not_matched");
                    builder_.CreateCondBr(ne0(matched), done_match, not_match);
                    builder_.SetInsertPoint(done_match);
                    push_outcome(k(1U), started, k(0U), k(0U));
                    rewind(record_start);
                    builder_.CreateBr(row_next);
                    builder_.SetInsertPoint(not_match);
                    auto* died = block("died");
                    builder_.CreateCondBr(ne0(dead), died, row_keep);
                    builder_.SetInsertPoint(died);
                    push_outcome(k(2U), started, env_line, env_column);
                    rewind(record_start);
                    builder_.CreateBr(row_next);
                } else {
                    // `cover sequence` (16.14.3): every match is a success; an
                    // attempt that ends without one is a failure.
                    auto* once_old = bit(guarded_old(existing_flag, add(blob, 2U)), 3U);
                    auto* once = builder_.CreateOr(once_old, matched);
                    if_then(ne0(matched), [&] {
                        push_outcome(k(1U), started, k(0U), k(0U));
                    });
                    alt_put(add(record_start, 2U),
                        builder_.CreateOr(k(128U | root_point), builder_.CreateShl(once, k(3U))));
                    auto* ended = block("ended");
                    builder_.CreateCondBr(ne0(dead), ended, row_keep);
                    builder_.SetInsertPoint(ended);
                    if_then(builder_.CreateICmpEQ(once, k(0U)), [&] {
                        push_outcome(k(2U), started, k(0U), k(0U));
                    });
                    rewind(record_start);
                    builder_.CreateBr(row_next);
                }
                break;
            }
            case semantic::sva::PropertyKind::negation: {
                // `not s`: the operand instance is the sequence started with
                // the attempt; it holds when s matched.
                const auto operand = static_cast<std::uint32_t>(root.child);
                reserve_alt(21U);
                put_header(record_start, plan_.root, start_tick, 0U, 1U);
                alt_put(add(record_start, 10U), k(0U));
                put_header(add(record_start, 11U), operand, start_tick, 128U, 0U);
                wr(l::h_heap_alt_used, add(record_start, 21U));
                auto* in_off = builder_.CreateSelect(is_existing, add(blob, 21U), ks(-1));
                auto* result = call_matcher(plan_.properties[operand].sequence, in_off, start_tick);
                auto* matched = builder_.CreateAnd(result, k(1U));
                auto* dead = builder_.CreateAnd(builder_.CreateLShr(result, k(1U)), k(1U));
                auto* done_match = block("operand_holds");
                auto* not_match = block("operand_pending");
                builder_.CreateCondBr(ne0(matched), done_match, not_match);
                builder_.SetInsertPoint(done_match);
                push_outcome(k(2U), started, position_word(property_position(plan_.root)),
                    position_word(property_position(plan_.root) + 1U));
                rewind(record_start);
                builder_.CreateBr(row_next);
                builder_.SetInsertPoint(not_match);
                auto* died = block("operand_fails");
                builder_.CreateCondBr(ne0(dead), died, row_keep);
                builder_.SetInsertPoint(died);
                push_outcome(k(1U), started, k(0U), k(0U));
                rewind(record_start);
                builder_.CreateBr(row_next);
                break;
            }
            default: {
                // `s |-> c`, `s |=> c`, `s #-# c`, `s #=# c` (Instance::
                // step_consequents): one consequent instance per match of the
                // antecedent s; the record is the header, the antecedent's
                // matcher while it lives, then the pending consequents.
                const std::uint32_t antecedent = root.sequence;
                const auto consequent_node = static_cast<std::uint32_t>(root.child);
                const auto& consequent = plan_.properties[consequent_node];
                const bool vacuous_consequent
                    = consequent.kind == semantic::sva::PropertyKind::vacuous;
                auto* input_flags = guarded_old(existing_flag, add(blob, 2U));
                auto* consequents_in = guarded_old(existing_flag, add(blob, 4U));
                auto* started_in = guarded_old(existing_flag, add(blob, 8U));
                auto* satisfied_in = bit(input_flags, 5U);
                auto* has_matcher_in = bit(input_flags, 7U);
                reserve_alt(10U);
                put_header(record_start, plan_.root, start_tick, 0U, 0U);
                wr(l::h_heap_alt_used, add(record_start, 10U));
                auto* antecedent_done = var("antecedent_done");
                auto* matcher_out = var("matcher_out");
                auto* antecedent_matched = var("antecedent_matched");
                set(antecedent_done, bit(input_flags, 4U));
                auto* input_matcher = add(blob, 10U);
                if_then(builder_.CreateICmpEQ(get(antecedent_done), k(0U)), [&] {
                    auto* matcher_start = rd(l::h_heap_alt_used);
                    auto* in_off = builder_.CreateSelect(ne0(has_matcher_in), input_matcher, ks(-1));
                    auto* result = call_matcher(antecedent, in_off, start_tick);
                    set(antecedent_matched, builder_.CreateAnd(result, k(1U)));
                    auto* dead = builder_.CreateAnd(builder_.CreateLShr(result, k(1U)), k(1U));
                    if_else(ne0(dead), [&] {
                        rewind(matcher_start);
                        set(antecedent_done, k(1U));
                    }, [&] {
                        set(matcher_out, k(1U));
                    });
                });
                // Where the input's consequents begin: past the antecedent's
                // matcher record (five words, its threads, the join count).
                auto* consequent_at = var("consequent_at");
                set(consequent_at, builder_.CreateSelect(ne0(has_matcher_in),
                    add(input_matcher,
                        matcher_record_length(has_matcher_in, input_matcher, antecedent)),
                    input_matcher));
                auto* consequents = add(consequents_in, get(antecedent_matched));
                auto* total_consequents = add(started_in, get(antecedent_matched));
                auto* nonvacuous = var("nonvacuous");
                auto* pending_consequents = var("pending_consequents");
                auto* each = var("consequent");
                auto* new_start = plan_.properties[plan_.root].overlapped ? tick : add(tick, 1U);
                for_count(each, total_consequents, [&] {
                    auto* is_new = builder_.CreateICmpUGE(get(each), started_in);
                    auto* input_flag = builder_.CreateZExt(builder_.CreateNot(is_new), i64_);
                    auto* at_input = get(consequent_at);
                    auto* input_start = guarded_old(input_flag, add(at_input, 1U));
                    auto* c_start = builder_.CreateSelect(is_new, new_start, input_start);
                    auto* c_flags_in = guarded_old(input_flag, add(at_input, 2U));
                    auto* has_matcher = bit(c_flags_in, 7U);
                    auto* input_length = k(10U);
                    if (!vacuous_consequent) {
                        input_length = builder_.CreateSelect(ne0(has_matcher),
                            add(matcher_record_length(has_matcher, add(at_input, 10U),
                                    consequent.sequence),
                                10U),
                            k(10U));
                    }
                    auto* c_record = rd(l::h_heap_alt_used);
                    reserve_alt(10U);
                    put_header(c_record, consequent_node, c_start, 0U, 0U);
                    wr(l::h_heap_alt_used, add(c_record, 10U));
                    auto* decided = var("decided");
                    auto* holds = var("holds");
                    auto* vacuous = var("vacuous");
                    auto* fail_line = var("consequent_line");
                    auto* fail_column = var("consequent_column");
                    // Instance::step: nothing before the instance's start.
                    if_then(builder_.CreateICmpSGE(tick, c_start), [&] {
                        if (vacuous_consequent) {
                            set(decided, k(1U));
                            set(holds, k(1U));
                            set(vacuous, k(1U));
                            return;
                        }
                        alt_put(add(c_record, 2U), k(128U));
                        auto* in_off = builder_.CreateSelect(ne0(has_matcher),
                            add(at_input, 10U), ks(-1));
                        auto* result = call_matcher(consequent.sequence, in_off, c_start);
                        auto* matched = builder_.CreateAnd(result, k(1U));
                        auto* dead = builder_.CreateAnd(builder_.CreateLShr(result, k(1U)), k(1U));
                        if_else(ne0(matched), [&] {
                            set(decided, k(1U));
                            set(holds, k(1U));
                        }, [&] {
                            if_then(ne0(dead), [&] {
                                set(decided, k(1U));
                                set(fail_line, builder_.CreateLoad(i64_, env_cell(4U)));
                                set(fail_column, builder_.CreateLoad(i64_, env_cell(5U)));
                            });
                        });
                    });
                    auto* is_decided = ne0(get(decided));
                    auto* settle = block("consequent_decided");
                    auto* pending = block("consequent_pending");
                    auto* advance = block("consequent_next");
                    builder_.CreateCondBr(is_decided, settle, pending);
                    builder_.SetInsertPoint(pending);
                    set(pending_consequents, add(get(pending_consequents), 1U));
                    builder_.CreateBr(advance);
                    builder_.SetInsertPoint(settle);
                    rewind(c_record);
                    // `|->`: a failed consequent fails the attempt at once;
                    // `#-#`: a held one holds it.
                    auto* ends = builder_.CreateICmpEQ(get(holds), k(implication ? 0U : 1U));
                    auto* ending = block("attempt_decided");
                    auto* continuing = block("attempt_goes_on");
                    builder_.CreateCondBr(ends, ending, continuing);
                    builder_.SetInsertPoint(ending);
                    if (implication) {
                        push_outcome(k(2U), started, get(fail_line), get(fail_column));
                    } else {
                        push_outcome(builder_.CreateSelect(ne0(get(vacuous)), k(3U), k(1U)),
                            started, k(0U), k(0U));
                    }
                    rewind(record_start);
                    builder_.CreateBr(row_next);
                    builder_.SetInsertPoint(continuing);
                    set(nonvacuous, builder_.CreateOr(get(nonvacuous),
                        builder_.CreateXor(get(vacuous), k(1U))));
                    builder_.CreateBr(advance);
                    builder_.SetInsertPoint(advance);
                    set(consequent_at, add(at_input, input_length));
                });
                auto* satisfied = builder_.CreateOr(satisfied_in, get(nonvacuous));
                auto* resolved = builder_.CreateAnd(ne0(get(antecedent_done)),
                    builder_.CreateICmpEQ(get(pending_consequents), k(0U)));
                auto* over = block("attempt_over");
                auto* goes_on = block("attempt_pending");
                builder_.CreateCondBr(resolved, over, goes_on);
                builder_.SetInsertPoint(over);
                if (implication) {
                    auto* vacuous_end = builder_.CreateOr(builder_.CreateICmpEQ(consequents, k(0U)),
                        builder_.CreateICmpEQ(satisfied, k(0U)));
                    push_outcome(builder_.CreateSelect(vacuous_end, k(3U), k(1U)), started, k(0U),
                        k(0U));
                } else {
                    push_outcome(k(2U), started, position_word(property_position(plan_.root)),
                    position_word(property_position(plan_.root) + 1U));
                }
                rewind(record_start);
                builder_.CreateBr(row_next);
                builder_.SetInsertPoint(goes_on);
                alt_put(add(record_start, 2U),
                    builder_.CreateOr(builder_.CreateOr(builder_.CreateShl(get(matcher_out), k(7U)),
                                          builder_.CreateShl(get(antecedent_done), k(4U))),
                        builder_.CreateShl(satisfied, k(5U))));
                alt_put(add(record_start, 4U), consequents);
                alt_put(add(record_start, 8U), get(pending_consequents));
                builder_.CreateBr(row_keep);
                break;
            }
            }

            // The attempt survives: its row moves to the kept prefix.
            builder_.SetInsertPoint(row_keep);
            auto* length = sub(rd(l::h_heap_alt_used), record_start);
            auto* out_row = add(rd(l::h_attempts_off), mul(get(kept), l::attempt_stride));
            wr(add(out_row, l::a_started), started);
            wr(add(out_row, l::a_blob), record_start);
            wr(add(out_row, l::a_length), length);
            wr(add(out_row, l::a_serial), get(serial));
            wr(add(out_row, l::a_flags), get(flags));
            set(kept, add(get(kept), 1U));
            set(stepping_kept, add(get(stepping_kept), builder_.CreateAnd(get(flags), k(1U))));
            builder_.CreateBr(row_next);
            builder_.SetInsertPoint(row_next);
        });
        const auto end_pass = [&] {
            // end_pass: the alternate heap becomes the current one.
            wr(l::h_attempts_count, get(kept));
            auto* current = rd(l::h_heap_off);
            wr(l::h_heap_off, rd(l::h_heap_alt_off));
            wr(l::h_heap_alt_off, current);
            wr(l::h_heap_used, rd(l::h_heap_alt_used));
            wr(l::h_heap_alt_used, k(0U));
            wr(l::h_steps_active, add(rd(l::h_requests_count), get(stepping_kept)));
        };
        if (!locals_plan) {
            end_pass();
        } else {
            // A tick that missed a value did not happen (Monitor::tick): the
            // state words return from the snapshot (a region that grew keeps
            // its new place and capacity, and a ring its head: growth moved
            // its entries oldest first to slot 0), the requests stay in the
            // memo, and the calls it queued are dropped.
            if_else(ne0(builder_.CreateLoad(i64_, env_cell(6U))), [&] {
                auto* from = add(rd(l::h_heap_off), get(snapshot_at));
                for (const auto field : { l::h_tick, l::h_last_start, l::h_flags,
                         l::h_steps_active, l::h_next_serial, l::h_time, l::h_attempts_count,
                         l::h_outcomes_count, l::h_started_count, l::h_events_count,
                         l::h_requests_count, l::h_heap_used, l::h_last_fail_line,
                         l::h_last_fail_column, l::h_pop_serial, l::h_inst_events_count }) {
                    wr(field, rd(add(from, static_cast<std::uint64_t>(field))));
                }
                for (std::uint64_t word = 0U; word < clock_words; ++word) {
                    wr(add(rd(l::h_clocks_off), word), rd(add(from, l::header_words + word)));
                }
                auto* rows = add(from, l::header_words + clock_words);
                auto* row_word = var("restore_row");
                for_count(row_word, mul(rd(l::h_attempts_count), l::attempt_stride), [&] {
                    wr(add(rd(l::h_attempts_off), get(row_word)), rd(add(rows, get(row_word))));
                });
                auto* requests = add(rows, mul(rd(l::h_attempts_count), l::attempt_stride));
                auto* request_word = var("restore_request");
                for_count(request_word, mul(rd(l::h_requests_count), l::request_stride), [&] {
                    wr(add(rd(l::h_requests_off), get(request_word)),
                        rd(add(requests, get(request_word))));
                });
                wr(l::h_heap_alt_used, k(0U));
                wr(l::h_calls_used, k(0U));
                wr(l::h_calls_taken, k(0U));
            }, end_pass);
            set(snapshot_live, k(0U));
        }
        builder_.CreateBr(after);

        builder_.SetInsertPoint(after);
        llvm::Value* missed = nullptr;
        if (locals_plan) {
            // A multiclocked evaluation without a tick leaves the snapshot's
            // words; a tick that found every value empties the memo.
            if_then(ne0(get(snapshot_live)), [&] { wr(l::h_heap_used, get(snapshot_at)); });
            missed = ne0(builder_.CreateLoad(i64_, env_cell(6U)));
            if_then(builder_.CreateNot(missed), [&] {
                wr(l::h_memo_used, k(0U));
                wr(l::h_memo_pending, k(0U));
            });
            missed = ne0(builder_.CreateLoad(i64_, env_cell(6U)));
        }
        if (check_) {
            call_check(1U);
        }
        {
            // The attempt-start and step reports a library asked for.
            auto* bound = builder_.CreateICmpNE(builder_.CreateLoad(i32_,
                                                    builder_.CreateConstInBoundsGEP1_64(i8_, frame_, 112U)),
                k32(0U));
            auto* events = builder_.CreateOr(ne0(rd(l::h_events_count)),
                ne0(rd(l::h_inst_events_count)));
            if_then(builder_.CreateOr(bound, events), [&] {
                auto* post_type = llvm::FunctionType::get(llvm::Type::getVoidTy(context_),
                    { ptr_, i32_ }, false);
                auto post = module_.getOrInsertFunction("fsim_sk_sva_post", post_type);
                builder_.CreateCall(post_type, post.getCallee(), { frame_, at_ });
                check_status();
            });
        }
        // The pending outcomes, or minus the requests of a tick that missed
        // values (the assertion process answers them and ticks again).
        llvm::Value* tick_result = rd(l::h_outcomes_count);
        if (missed != nullptr) {
            tick_result = builder_.CreateSelect(ne0(builder_.CreateLoad(i64_, env_cell(6U))),
                sub(k(0U), rd(l::h_memo_pending)), tick_result);
        }
        builder_.CreateStore(tick_result,
            builder_.CreateInBoundsGEP(i64_, registers_, mul(result_register, 2U)));
        builder_.CreateStore(k(0U),
            builder_.CreateInBoundsGEP(i64_, registers_, add(mul(result_register, 2U), 1U)));
        if (sva_verify_enabled()) {
            auto verify_type = llvm::FunctionType::get(llvm::Type::getVoidTy(context_),
                { ptr_, ptr_, i32_ }, false);
            auto verify = module_.getOrInsertFunction("fsim_sk_sva_verify", verify_type);
            builder_.CreateCall(verify_type, verify.getCallee(),
                { frame_, registers_, at_ });
            check_status();
        }
        builder_.CreateRetVoid();
        return fn_;
    }

    void call_check(const std::uint32_t phase)
    {
        auto* check_type = llvm::FunctionType::get(llvm::Type::getVoidTy(context_),
            { ptr_, ptr_, i32_, i32_ }, false);
        auto check = module_.getOrInsertFunction("fsim_sk_sva_check", check_type);
        builder_.CreateCall(check_type, check.getCallee(),
            { frame_, registers_, at_, k32(phase) });
        check_status();
    }
};

} // namespace

llvm::Function* emit_sva_automaton(llvm::Module& module, const detail::SvaNativePlan& plan,
    const bool check, const std::string& name)
{
    SvaAutomatonEmitter emitter(module, plan, check);
    return emitter.tick_function(name);
}

llvm::FunctionType* sva_automaton_type(llvm::LLVMContext& context)
{
    return SvaAutomatonEmitter::automaton_type(context);
}

std::vector<std::uint64_t> sva_position_words(const detail::SvaNativePlan& plan)
{
    return SvaAutomatonEmitter::position_words(plan);
}

} // namespace fsim::compiler
