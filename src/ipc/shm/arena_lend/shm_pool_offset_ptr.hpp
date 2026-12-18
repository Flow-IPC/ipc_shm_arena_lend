/* Flow-IPC: SHM-jemalloc
 * Copyright (c) 2023 Akamai Technologies, Inc.; and other contributors.
 * Each commit is copyright by its respective author or author's employer.
 *
 * Licensed under the MIT License:
 *
 * Permission is hereby granted, free of charge, to any person obtaining a copy
 * of this software and associated documentation files (the "Software"), to deal
 * in the Software without restriction, including without limitation the rights
 * to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
 * copies of the Software, and to permit persons to whom the Software is
 * furnished to do so, subject to the following conditions:
 *
 * The above copyright notice and this permission notice shall be included in
 * all copies or substantial portions of the Software.
 *
 * THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
 * IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
 * FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
 * AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
 * LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
 * OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN
 * THE SOFTWARE. */

/// @file
#pragma once

#include "ipc/shm/arena_lend/detail/shm_pool_offset_ptr_data.hpp"
#include <boost/interprocess/detail/type_traits.hpp> // For add_reference<>, as std::add_lvalue_reference<> not enough.

namespace ipc::shm::arena_lend
{

/**
 * The *fancy pointer* type used by arena-lending SHM-providers (at least SHM-jemalloc), especially to enable the
 * storage, in shared memory, of SHM-compliant containers parameterized to use SHM-aware allocators (in particular
 * our stl::Stateless_allocator).
 *
 * @note The best-known fancy-pointer type is Boost's `offset_ptr`; it is elegant, simple, and fast (comparably so
 *       to a vanilla pointer).  It works well in the SHM/SHM-container context but only if a SHM-stored pointer may
 *       point only inside the same SHM-pool; an unacceptable limitation in our case, where an arena consists of
 *       N SHM-pools.
 *
 * Typically an end user need not mention this type directly; rather it is best to use SHM-compliant containers
 * (`boost::container::...`, `boost::unordered_*`, `flow::util::Basic_blob`) parameterized on, e.g.,
 * jemalloc::Ipc_arena::Allocator (=> `stl::Stateless_allocator`); the latter will automatically use
 * `Shm_pool_offset_ptr<T>` (as opposed to the typical `T*`) for internal pointer storage.  There are other
 * patterns, but we stop here, as the discussion would apply to fancy-pointer types (for example, `bipc::offset_ptr`)
 * generally, not just this one.
 *
 * ### Size, performance ###
 *
 * Crucially, `sizeof(*this)` shall equal `sizeof(void*)`.
 *
 * (The remaining perf summary is informal, intended as practical info.  It assumes #Repository is set as explained
 * in the next section.)
 *
 * There are performance notes in the various APIs' doc headers.  For your convenience, a through-line from those is
 * as follows:
 *   - get() and pointer_to(), while coded for speed (inside `Repository`), are nevertheless generally more
 *     expensive than `bipc::offset_ptr` and raw-pointer counterparts.  However:
 *   - The remaining operations are, outside of certain corner cases, comparable in speed to their
 *     `offset_ptr` and raw-pointer counterparts.
 *
 * To help picture it: get() involves a hash-map lookup by integer (map size = all SHM-pools internally tracked in
 * `Repository`).  pointer_to() involves a binary search through integers (array size = ditto).
 *
 * ### What is the template parameter `Repository_t`? ###
 *
 * @note The following information is public-facing, formally, but if one follows the suggestion above to let allocators
 *       deal with fancy pointers, then there should be no need to read the following.
 *
 * The essential (compile-time) knob is #Repository.  A `*this` can work in either of two modes
 * of operation: owner-side (SHM-jemalloc: use centered on `jemalloc::Ipc_arena::construct<T>()`) and borrower-side
 * (SHM-jemalloc: use centered on `jemalloc::Shm_session::borrow_object<T>()`).  (By parameterizing allocator(s) in
 * the definition of `T` on either side, one essentially sets the switch to one of the two modes.)
 *   - Borrower-side: The fancy-pointer is never used to allocate or deallocate: only to access already-allocated --
 *     typically by container type(s) via allocator(s) -- in-SHM buffers.  Hence one dereferences the pointer
 *     to read (possibly write; that topic omitted here though) in an allocated buffer; but one does not
 *     get a "new" pointer from an allocating function nor pass-in a pointer to a deallocating function.
 *   - Owner-side: Same as borrower-side; and additionally used to allocate/deallocate.  E.g.:
 *     stl::Stateless_allocator::allocate() would return a Shm_pool_offset_ptr; stl::Stateless_allocator::deallocate()
 *     would take a Shm_pool_offset_ptr as arg.
 *
 * That said, the knob is not an actual flag or two-value enumeration; rather we let the owner-or-borrower
 * behavior manifest by internally invoking the `static` methods `Repository::to_address()` (a/k/a forward-lookup)
 * and/or `Repository::from_address()` (a/k/a reverse-lookup).  These are expected to work in the appropriate
 * ways, as dictated by the above context and related internal design.  Flow-IPC shall supply a
 * particular #Repository for owner-side work, or else another for borrower-side.  The internal-dev-oriented
 * section "Impl" below gets into the specifics.  Here we omit those details, as they are internal and shall be
 * auto-set (at compile time) for you, if you (as recommended) use aliases like (e.g.)
 * `jemalloc::Ipc_arena::Allocator` and `session::shm::arena_lend::jemalloc::Session_mv::Borrower_allocator`.
 *
 * @note If you are reading generated documentation: The Impl section is omitted in the public-facing-only
 *       docs; but visible in the full-code-reference docs.
 *
 * @internal
 *
 * ### Impl ###
 *
 * Shm_pool_offset_ptr implementation is structured as follows.  A full-featured fancy-pointer type needs to
 * have a fairly extensive API, with various subtle -- not necessarily algorithmically interesting -- boiler-plate
 * aspects.  A decent class API to use as a model/starting point is `boost::interprocess::offset_ptr` (see note
 * above contrasting it with `*this`).  Thus you'll see that API (which, incidentally, includes various free
 * functions/operators such as `+` and `<`) here.
 *
 * However, the algorithmically-interesting core of a `*this` is a detail::Shm_pool_offset_ptr_data.  A `*this`
 * stores, exclusively, one of those (#m_data); and -- code-wise -- eventually forwards ~anything interesting to
 * that guy.  Thus `Shm_pool_offset_ptr_data` is free to have a minimalistic API (without naming conventions
 * forced on it by the fancy-pointer concept), while a `*this` handles various remaining boiler-plate on top
 * of #m_data.  E.g.: there is detail::Shm_pool_offset_ptr_data::increment() which takes a signed integer value in
 * bytes; then Shm_pool_offset_ptr operators `+=`, `+`, `-=`, ... are built on it (directly or indirectly) while
 * multiplying `T`-count arg (or 1) by `sizeof(T)` and inverting sign where appropriate.
 *
 * As of this writing #Repository is in fact either detail::Owner_shm_pool_repository
 * (owner-side) or ipc::session::shm::arena_lend::detail::Borrower_shm_pool_collection_repository (borrower-side)
 * (both parameterized on `Arena`; so jemalloc::Ipc_arena in the case of SHM-jemalloc).  Formally, though,
 * the requirements on #Repository (really, `Repository::to_address()` and `Repository::from_address()`) are
 * dictated by `Shm_pool_offset_ptr_data` (#Data); see its doc header if interested.
 *
 * The last sentence also applies to #S_CAN_STORE_RAW_PTR.
 *
 * @todo Perhaps arena_lend::Shm_pool_offset_ptr tparam set should feature an actual owner-versus-borrower flag
 * plus an `Arena` type, further configuring the detail::Shm_pool_offset_ptr_data instance by deducing
 * the appropriate detail::Shm_pool_offset_ptr_data::Repository tparam, rather than itself featuring (as it does now)
 * a `Repository_t` tparam.  There would then be no hand-wringing in the doc header containing this to-do, w/r/t
 * what's public-facing and what's not.  It does not look like the direct parameterization by `Repository_t` of
 * the public-facing fancy-pointer type is useful, nor is some future usefulness apparent.  If it were to become
 * apparent later, an in-between class template can be added at that time. / Incidentally: tparam `CAN_STORE_RAW_PTR`
 * actually, effectively, *is* (or anyway equals in practice) that hypothetical owner-versus-borrower flag.
 * So it could be a matter of renaming it, adding `Arena`, removing `Repository_t`, and moving the deduction of
 * the latter from outside Shm_pool_offset_ptr into it.
 *
 * @endinternal
 *
 * @tparam T
 *         The pointee's type (analogous to the `T` in `T*`).
 * @tparam Repository_t
 *         See above section about `Repository`.
 * @tparam Difference_type
 *         Please just set it to `int` for now.  (See to-do in `arena_lend_fwd.hpp` about eliminating this knob.)
 * @tparam CAN_STORE_RAW_PTR
 *         An impl detail.  In practice, though, this shall be `true` owner-side and `false` borrower-side.
 */
template<typename T, typename Repository_t,
         typename Difference_type, // See to-do in arena_lend_fwd.hpp about eliminating this.
         bool CAN_STORE_RAW_PTR>
class Shm_pool_offset_ptr
{
public:
  // Types.

  /// Alias for template parameter `T`; may be useful for generic programming.
  using Pointed_type = T;

  /// Alias for template parameter `Repository_t`; may be useful for generic programming.
  using Repository = Repository_t;

  /// Alias for `std::pointer_traits` compliance.
  using element_type = Pointed_type;

  /**
   * Given a concrete type representing fancy-pointer to `T`, this is the identical fancy-pointer type excepting
   * to `U` instead.  E.g., one might point to `void` (binary buffers); or a to a node type `U` (in a node-based
   * container context) that stores a `T`.
   *
   * @tparam U
   *         The target #Pointed_type.
   */
  template<typename U>
  using Rebind = Shm_pool_offset_ptr<U, Repository, Difference_type, CAN_STORE_RAW_PTR>;

  /// Alias for `std::pointer_traits` compliance.
  template<typename U>
  using rebind = Rebind<U>;

  /// Alias for `std::pointer_traits` and `std::iterator_traits` compliances, at least.
  using difference_type = Difference_type;

  /// Pointee type `T` (#Pointed_type) with any `const` and/or `volatile` qualifiers removed.
  using Value = std::remove_cv_t<Pointed_type>;

  /// Alias for `std::iterator_traits` compliance.
  using value_type = typename std::remove_cv<Pointed_type>::type;

  /**
   * The raw pointer type counterpart to `Shm_pool_offset_ptr<Pointed_type>`.
   * In particular get() returns one; pointer_to() takes one.
   */
  using Pointer = Pointed_type*;

  /// Alias for `std::iterator_traits` compliance.
  using pointer = Pointer;

  /**
   * Essentially `Pointed_type&` without breaking things when #Pointed_type is `void`.
   *
   * @internal
   *
   * Unfortunately `std::add_lvalue_reference<>` doesn't save us here, as we refer to `Reference arg` in some
   * signatures; with `Pointed_type` being `void` it fails to compile.  It is admittedly cheesy, and mildly
   * dangerous w/r/t maintenance, to reuse a bipc-internal thing.
   *
   * @todo Avoid using Boost-internal `ipcdetail::` things in the impl of Shm_pool_offset_ptr.
   */
  using Reference = typename ::ipc::bipc::ipcdetail::add_reference<Pointed_type>::type;

  /// Alias for `std::iterator_traits` compliance.
  using reference = Reference;

  /// Alias for `std::iterator_traits` compliance.
  using iterator_category = std::random_access_iterator_tag;

  // Constants.

  /// Alias constant for template parameter `CAN_STORE_RAW_PTR`; may be useful for generic programming.
  static constexpr bool S_CAN_STORE_RAW_PTR = CAN_STORE_RAW_PTR;

  // Constructors/destructor.

  /// Default constructor; internally it just inits the bits to zero.
  Shm_pool_offset_ptr() = default;

  /**
   * Construct from raw pointer which may be null.  As a result get() shall yield the input pointer.
   *
   * @see pointer_to() which just invokes this ctor.
   * @see get() which is, in a sense, the reverse of this ctor.
   *
   * Corner case: If #S_CAN_STORE_RAW_PTR is `false`, and `p` is neither `nullptr` nor belongs to #Repository,
   * then behavior is undefined.  Proper use of an arena-lending SHM-provider (at least SHM-jemalloc) will
   * avoid this situation.
   *
   * ### Performance ###
   * In the non-null case this involves `Repository::from_address()` a/k/a reverse lookup.  As of this writing this,
   * given Flow-IPC-supplied `Repository`s in practice,
   *   - executes a binary search through a sorted array of SHM-pool base vaddrs plus simple offset arithmetic;
   *   - involves minimal lock contention.
   *
   * It is however more computationally expensive than `bipc::offset_ptr`'s equivalent op which basically just
   * performs a subtraction against `this`.  Care is generally taken to avoid this operation (and/or `pointer_to()`
   * which calls us) and its inverse, get(), when one can instead perform, effectively, a `+=` on a
   * `Shm_pool_offset_ptr` instead.
   *
   * @param p
   *        The raw pointer.
   */
  Shm_pool_offset_ptr(Pointer p);

  /**
   * Copy constructor; internally it just copies the bits.
   *
   * ### Subtleties ###
   * This is specified explicitly, instead of just letting it be autogenerated without mentioning it at all,
   * because of the presence of the other almost-copy constructor taking a source object of the same template
   * but different concrete type.
   *
   * By rules of C++, we must specify it as taking a `const` ref, as opposed to by value, so as to avoid infinite
   * copy ctor recursion.  The rest of the API intentionally takes args by value, as in our case
   * `sizeof(*this) == sizeof(void*)`, so the indirection of references only slows things down (assuming we
   * are trivially copyable in the first place especially).  As for the copy ctor technically taking a ref shouldn't
   * matter; the optimizer will take care of it.
   *
   * @internal
   *
   * In-line (not outside-class-body) `= default` to preserve triviality of `*this`es; so among other things
   * they are passed around via register, like vanilla raw pointers.
   *
   * @endinternal
   *
   * @param src
   *        Copied pointer.
   */
  Shm_pool_offset_ptr(const Shm_pool_offset_ptr& src) = default;

  /**
   * Equivalent to the copy constructor, except that #Pointed_type for `*this` and `src` -- while still essentially
   * the same -- differs (only) w/r/t `const` and/or `volatile` qualifiers.  Internally it is equivalent to the
   * plain copy ctor.
   *
   * (And/or: #S_CAN_STORE_RAW_PTR may differ between `*this` and `src`.  We do not recommend relying on
   * this, nor does Flow-IPC itself rely on this.  This capability may be removed, potentially soon, as an
   * essentially unused feature with pointless maintenance costs (at which point this ctor would cover only the
   * `const`/`volatile` technicality and thus will otherwise be ~equivalent to copy ctor).  As such we intentionally
   * avoid describing the contract for this case.)
   *
   * @tparam Src_pointed_type
   *         Type #Pointed_type for `src`.
   * @tparam SRC_CAN_STORE_RAW_PTR
   *         Value #S_CAN_STORE_RAW_PTR for `src`.
   * @param src
   *        Copied pointer.
   * @param unused_type_arg
   *        Unused; for overload resolution via SFINAE.
   */
  template<typename Src_pointed_type, bool SRC_CAN_STORE_RAW_PTR>
  Shm_pool_offset_ptr(Shm_pool_offset_ptr<Src_pointed_type, Repository_t, Difference_type, SRC_CAN_STORE_RAW_PTR> src,
#ifdef IPC_DOXYGEN_ONLY // Doxygen (at least 1.9.4) has trouble with the real form.
                      Enable_if_pointed_types_are_inter_convertible_and_same_mod_cv*
#else
                      std::enable_if_t<std::is_convertible_v<Src_pointed_type*, Pointer>
                                       && std::is_same_v<std::remove_cv_t<Src_pointed_type>,
                                                         std::remove_cv_t<Pointed_type>>>*
#endif
                        unused_type_arg = nullptr);
  /**
   * Construct from `src` for which #Pointed_type, while convertible to `*this` #Pointed_type, is not the same
   * type (after ignoring any differences w/r/t `const` and/or `volatile` qualifiers).
   *
   * (And: #S_CAN_STORE_RAW_PTR may differ between `*this` and `src`.  We do not recommend relying on
   * this, nor does Flow-IPC itself rely on this.  This capability may be removed, potentially soon, as an
   * essentially unused feature with pointless maintenance costs.)
   *
   * ### What it actually does / Performance ###
   * It executes `src.get()` (yielding a raw pointer `Src_pointed_type*`), converts that via
   * `static_cast` to `Pointed_type*` a/k/a #Pointer, and lastly delegates to the ctor that takes #Pointer.
   *
   * In the (mainstream) case wherein `!src.is_raw()` that means `Repository::to_address()`, followed by
   * the cast (which in some inheritance scenarios adds an offset), followed by `Repository::from_address()`.
   *
   * @todo Perf: Unfortunately the `Repository::*_address()` calls are slow as compared to a similar vanilla
   * pointer conversion, which at worst does only our middle step (the cast <=> offset addition); the to-do
   * is to do our best to achieve the same when possible; also ~repeat for Boost's
   * `static_cast_from()`, `const_cast_from()`.
   *
   * @internal
   *
   * The to-do's difficulty, such as it is, applies to the case where `static_cast<Pointer>(src.get())` would indeed
   * yield a value different (by an offset that depends on the types involved) from the input, due to inheritance
   * between `Src_pointed_type` and `Pointed_type`.  `static_cast<>` itself takes care of it, but it needs a
   * pointer (or reference), while we have a fancy-pointer.  `.get()` gets it but involves a fwd-lookup in the
   * mainstream case; plus the rev-lookup to get a fancy-pointer again after the cast.  We can however use
   * detail::Shm_pool_offset_ptr_data::increment(), the trick being to figure out, ourselves, what the offset arg to
   * that should be.  (Additionally, there is the case where one of the `Pointed_type`s is `void`.)
   *
   * @endinternal
   *
   * @tparam Src_pointed_type
   *         Type #Pointed_type for `src`.
   * @tparam SRC_CAN_STORE_RAW_PTR
   *         Value #S_CAN_STORE_RAW_PTR for `src`.
   * @param src
   *        Source pointer.
   * @param unused_type_arg
   *        Unused; for overload resolution via SFINAE.
   */
  template<typename Src_pointed_type, bool SRC_CAN_STORE_RAW_PTR>
  Shm_pool_offset_ptr
    (const Shm_pool_offset_ptr<Src_pointed_type, Repository_t, Difference_type, SRC_CAN_STORE_RAW_PTR>& src,
#ifdef IPC_DOXYGEN_ONLY // Doxygen (at least 1.9.4) has trouble with the real form.
     Enable_if_pointed_types_are_inter_convertible_but_different_mod_cv*
#else
     std::enable_if_t<std::is_convertible_v<Src_pointed_type*, Pointer>
                      && (!std::is_same_v<std::remove_cv_t<Src_pointed_type>,
                                          std::remove_cv_t<Pointed_type>>)>*
#endif
       unused_type_arg = nullptr);

  // Methods.

  /**
   * As required by `pointer_traits`: essentially converts a raw `Pointed_type*` (given as a `Pointed_type&`)
   * to the equivalent fancy-pointer.  So the returned object's `.get()` shall equal the original input `&src`.
   *
   * ### Performance ###
   * As `pointer_to()` simply invokes the `Pointer`-taking ctor on `&src`, see its doc header.
   *
   * @param src
   *        The pointee.
   * @return See above.
   */
  static Shm_pool_offset_ptr pointer_to(Reference src);

  /**
   * Copy assignment, which acts similarly to the plain copy ctor.  Without declaring it explicitly, some compilers
   * (at least clang-17) warn due to the presence of the `= default`ed copy-ctor.
   *
   * @internal
   *
   * In-line (not outside-class-body) `= default` to preserve triviality of `*this`es; so among other things
   * they are passed around via register, like vanilla raw pointers.
   *
   * @endinternal
   *
   * @param src
   *        Copied pointer.
   * @return `*this`.
   */
  Shm_pool_offset_ptr& operator=(const Shm_pool_offset_ptr& src) = default;

  /**
   * Computes or retrieves the raw address represented by `*this` fancy-pointer; it may be null.
   *
   * @see the various dereferencing operators which all involve this method.
   * @see pointer_to() which is, in a sense, the reverse of this method.
   *
   * ### Performance ###
   * If not null, consider the (mainstream) case wherein `this->is_raw() == false`.  Then: get() involves
   * `Repository::to_address()` a/k/a forward lookup.  For your convenience here is what's involved in practice,
   * given Flow-IPC-supplied `Repository`s.
   *   - It executes a lookup in a hash-map of SHM-pool base vaddrs, keyed by IDs including the one stored
   *     within `*this`-stored bits (plus simple offset arithmetic).  As for the map:
   *   - Owner-side: it accesses a thread-local map (no locking).
   *   - Borrower-side: accesses a thread-local map (minimal lock contention).
   *
   * It is, overall, more computationally expensive than `bipc::offset_ptr`'s equivalent op which basically just
   * adds the stored integer to `this`.  Care is generally taken to avoid this operation and its reverse,
   * pointer_to(), when one can instead perform, effectively, a `+=` on a `Shm_pool_offset_ptr` instead.
   *
   * @return See above.
   */
  Pointer get() const;

  /**
   * Operator equivalent to get().
   *
   * @return See above.
   */
  Pointer operator->() const;

  /**
   * Dereference operator: Return get() dereferenced; if get() is null then behavior undefined.
   *
   * @return See above.
   */
  Reference operator*() const;

  /**
   * Indexing operator: Equivalent to dereferencing `operator*()`, except that the pointer is advanced,
   * as by `+= offset`.  As with `operator*()`: if get() is null then behavior undefined.
   *
   * @param offset
   *        See operator+=().
   * @return See above.
   */
  Reference operator[](Difference_type offset) const noexcept;

  /**
   * Returns `false` if holding null; otherwise `true`; internally it just compares the bits to zero.
   *
   * @return See above.
   */
  explicit operator bool() const;

  /**
   * Returns `true` if holding null; otherwise `false`; internally it just compares the bits to zero.
   *
   * @return See above.
   */
  bool operator!() const;

  /**
   * Returns `true` if holding a non-null, raw pointer; otherwise `false`.
   *
   * If #S_CAN_STORE_RAW_PTR is `false`, then this always returns `false`.  Otherwise:
   *
   * For this to return `true`, the held pointer must have originated (directly w/r/t `*this` or indirectly by way
   * of a copy et al) from calling pointer_to() (or equivalent ctor) on an address outside any SHM-pool known
   * to #Repository at the time.  In practice this is typically something on the stack or heap, such as:
   *   - an address inside a stack-located `basic_string` short enough to use the small-string optimization
   *     (wherein the string contents are stored within the immediate object itself);
   *   - an address of the sentinel node of a stack-located `list`.
   *
   * Perf-wise this, at worst, compares certain stored bit sequences against zero.
   *
   * @return See above.
   */
  bool is_raw() const;

  /**
   * Returns `true` if holding a non-null pointer such that also `this->is_raw() == false`;
   * otherwise returns `false`.  It is implemented as a combination of is_raw() and the null-check operator.
   *
   * @see is_raw().
   *
   * @return See above.
   */
  bool is_offset() const;

  /**
   * Destructive pointer addition operator.  Behavior is undefined if `*this` stores null, and `offset != 0`.
   *
   * ### Performance ###
   * As of this writing this involves a computation no worse than combining the following:
   *   - checking a bit, or all bits, against zero;
   *   - a `+= offset` op applied to either all the bits or half the bits;
   *   - and change (basic arithmetic).
   *
   * Overall it is comparable to a raw-pointer or `bipc::offset_ptr` increment.
   *
   * @param offset
   *        Number of #Pointed_type object-lengths by which to advance `*this`; if negative then
   *        it is reversed by `-offset` object-lengths instead.
   * @return `*this`.
   */
  Shm_pool_offset_ptr& operator+=(Difference_type offset);

  /**
   * Pre-increment operator: Equivalent to `+= 1`.  Performance is no worse than for `+=`.
   *
   * @return See above.
   */
  Shm_pool_offset_ptr& operator++();

  /**
   * Post-increment operator: Saves copy of `*this`; executes pre-increment on `*this`; and returns the saved copy.
   *
   * @return See above.
   */
  Shm_pool_offset_ptr operator++(int);

  /**
   * Destructive pointer subtraction operator: Equivalent to `+= (-offset)`.  Performance is therefore
   * ~equal to that of `+=`.
   *
   * @param offset
   *        See above.
   * @return See above.
   */
  Shm_pool_offset_ptr& operator-=(Difference_type offset);

  /**
   * Pre-decrement operator: Equivalent to `-= 1`.  Performance is no worse than for `-=`.
   *
   * @return See above.
   */
  Shm_pool_offset_ptr& operator--();

  /**
   * Post-decrement operator: Saves copy of `*this`; executes pre-decrement on `*this`; and returns the saved copy.
   *
   * @return See above.
   */
  Shm_pool_offset_ptr operator--(int);

  /* This next thing -- "Free functions: Hidden friends." -- deserves some explanation.  We feel it's pretty subtle
   * in a very specific-to-C++ way that isn't necessarily common knowledge.  Other code, such as bipc::offset_ptr,
   * does this same thing, but there's typically no explanation as to why.  So:
   *
   * Below are 10 free functions that are also -- oddly enough -- declared/defined directly inside
   * the class (template) { body }.  They are free functions, in the first place, because they're operators
   * mimicking vanilla-pointer operators (ptr +/- offset, offset + ptr, ptr - ptr, ptr comp ptr).  (Some,
   * but not all (at least not `offset +/- ptr`), could be members, but this is overall insufficient for
   * fairly well-known reasons we don't get into here.  So bottom line, they ~need to be free functions.)
   * This raises a few stylistic objections.
   *   - As noted, it's -- naively speaking -- just kinda odd that these free functions are also in-class-body.
   *   - The Flow style guide mandates (with caveats and allowing for exceptions where needed in general)
   *     that each function have a (doc header-prefixed) prototype declaration and a separate { body } definition;
   *     in the case of member functions in particular it (albeit imperfectly) allows for separation of
   *     a class's API/docs from its impl.  Yet this combines the two.
   *   - They are all declared `friend`.  Yet only 4 of the 10 free operators actually need `friend`ship
   *     (they access operands' m_data members); the others do not.  So the situation for the other 6 is -- naively
         speaking -- also odd.
   *
   * Now to explain why we do it anyway and hence act counter to those objections.  Firstly we'll note that
   * boost::interprocess::offset_ptr does it just like this; so the inspiration originally came from there.
   * It is also likely to be used in fancy-pointer impls generally.  Why though?  Answer:
   *
   * Consider the straightforward counterfactual as to how this could be done: Declare these in nearby _fwd.hpp
   * as free function *templates*; define their bodies outside the class { body } in the present .hpp;
   * document them as `@relatesalso Shm_pool_offset_ptr` -- the usual.  Lastly, also as is typical, for the 4
   * functions that need m_data access, list them in the `friend` section below under `private:`.  The other 6
   * don't need it; so just don't.  There is no practical implication w/r/t inlined code generation sans LTO, as
   * they'd be templates, defined in the same .hpp, so LTO-less inlining would happen just fine if enabled.
   * Problem solved!
   *
   * However, no: problem not solved.   Take, for example, the `!=` operator.  A *this has to act ~same as
   * a vanilla pointer, and with vanilla pointers one routinely does (or at least can, and there's zero reason
   * to think some, say, STL code won't) rely on various conversions -- such as from nullptr -- on either side of
   * the `!=`.  With a template, these will not work the same way: the compiler has to first deduce a
   * template instance to use, based on the types of the operands, but it can't (or won't) deduce any required
   * conversion(s) at that stage.  So it'll probably just fail to compile (saying it's unable to deduce the
   * template arg types), if one uses a conversion on either side of `!=`.  That is because the hypothetical
   * function template -- which expects a Shm_pool_offset_ptr on each side -- does not match what's in the code.
   * E.g., `p != nullptr` does not match the expected sig `T != T`.
   *
   * On the other hand: if `!=` is defined inside the class body, then it is not a template; rather it is
   * merely part of the instantiation of the class template Shm_pool_offset_ptr<whatever>.  So there's not
   * function template instance to deduce.  Therefore the compiler will figure out any implicit conversions,
   * just as it does when one uses such `!=` syntax with vanilla pointers (or offset_ptr).  (The conversion-supporting
   * ctor(s), etc., have to exist, of course, and they do; but with a free function template the compiler
   * wouldn't reach the stage at which it would use these.)
   *
   * So, at that point, the reasoning goes:
   *   - We need a free function operator!=(), and...
   *   - ...we must declare this operator!=() body inside class { body } to avoid a 2nd layer of templateness...
   *   - ...but a free function cannot be inside class { body }, by definition...
   *   - ...except that C++ provides this (arguably obscure) loophole: *hidden friend*.  That's where one declares and
   *     simultaneously defines (counter to usual `friend`ship practice, where there's a friend decl and a body,
   *     separately) a `friend`-qualified free function right inside the class { body }.
   *   - So use that.
   *
   * It would be possible to remain purist about it and essentially compensate for the lack of implicit conversion
   * for the would-be free, non-in-line function template: Declare more overloads/variations; so like one overload
   * would take a nullptr_t on the right side; and many more.  Perhaps it's a decent alternative, but realistically
   * it means a wider bug/test surface and *way* more overloads/lines of code, and really it is no more readable --
   * less actually.  So we do the hidden-friend thing. */

  // Free functions: Hidden friends.  (Note preceding comment.)

  /**
   * Non-destructive pointer addition operator.  Implemented via copy construction and `+=`; shares the latter's
   * undefined-behavior behaviors.
   *
   * @param left
   *        Operand pointer.
   * @param offset
   *        See `operator+=()`.
   * @return Result.
   */
  friend Shm_pool_offset_ptr operator+(Shm_pool_offset_ptr left, Difference_type offset)
  {
    return left += offset;
  }

  /**
   * Equivalent to `right + offset`.
   *
   * @param right
   *        Operand pointer.
   * @param offset
   *        See above.
   * @return See above.
   */
  friend Shm_pool_offset_ptr operator+(Difference_type offset, Shm_pool_offset_ptr right)
  {
    return right + offset;
  }

  /**
   * Non-destructive pointer subtraction (by an offset) operator.  Implemented via copy construction and, ultimately,
   * `+=`; shares the latter's undefined-behavior behaviors.
   *
   * @param left
   *        Operand pointer.
   * @param offset
   *        See `operator-=()`.
   * @return Result.
   */
  friend Shm_pool_offset_ptr operator-(Shm_pool_offset_ptr left, Difference_type offset)
  {
    return left -= offset;
  }

  /**
   * Pointer-minus-pointer (signed distance) operator.  Recall this expresses the answer as a count of `Pointed_type`
   * object-lengths; a positive value indicates `ptr1 > ptr2`; negative indicates `ptr1 < ptr2`.
   *
   * Corner case: Formally, `ptr1` and `ptr2` must be some multiple of `sizeof(Pointed_type)` bytes apart --
   * else behavior is undefined.  (Informally/in practice: the magnitude of the result is a floor, if somehow
   * the distance in bytes is not a multiple of the object-length.)
   *
   * ### Performance ###
   * As of this writing this involves a subtle computation that, roughly speaking,
   *   - in most cases seen in practice: avoids `get()`-equivalent forward-lookups and is therefore ~comparable to
   *     raw-pointer or `bipc::offset_ptr`'s equivalent op;
   *   - performs 1 or 2 `get()`-equivalent forward-lookups, if it cannot be avoided.  In such case(s) it is
   *     more computationally expensive than `bipc::offset_ptr`'s equivalent op.
   *
   * Broadly speaking, the fast-path is one where either `ptr1` and `ptr2` both have is_raw() `== true` or,
   * more likely, `ptr1` and `ptr2` point into the same SHM-pool.  These usually, but not always, hold.
   *
   * @param ptr1
   *        The minuend of the subtraction.
   * @param ptr2
   *        The subtrahend of the subtraction.
   * @return See above.
   */
  friend Difference_type operator-(Shm_pool_offset_ptr ptr1, Shm_pool_offset_ptr ptr2)
  {
    /* Careful: divide by a *signed* sizeof; else the (possibly negative) distance converts to unsigned size_t,
     * possibly yielding garbage for negative distances. */
    using diff_t = typename Data::diff_t;
    return static_cast<Difference_type>(ptr1.m_data.distance_from(ptr2.m_data) // (Needs `friend` for real.)
                                        / static_cast<diff_t>(sizeof(Pointed_type)));
  }

  /**
   * Pointer equality operator.
   *
   * Assuming no prior formally-undefined (pathological) behavior, this returns `true` if and only if
   * `ptr1.get() == ptr2.get()`.
   *
   * ### Performance ###
   * In spirit, if not in every detail, the picture painted for the pointer-minus-pointer `operator-()` in its
   * doc header applies here as well.  Forward-lookups are mostly avoided; and whenever they are indeed avoided,
   * this is ~comparably (to `bipc::offset_ptr`) cheap.
   *
   * @param ptr1
   *        Operand pointer.
   * @param ptr2
   *        Operand pointer.
   * @return See above.
   */
  friend bool operator==(Shm_pool_offset_ptr ptr1, Shm_pool_offset_ptr ptr2)
  {
    return ptr1.m_data.equals(ptr2.m_data); // (Needs `friend` for real.)
  }

  /**
   * Equivalent to `!(ptr1 == ptr2)`.
   *
   * @param ptr1
   *        See above.
   * @param ptr2
   *        See above.
   * @return See above.
   */
  friend bool operator!=(Shm_pool_offset_ptr ptr1, Shm_pool_offset_ptr ptr2)
  {
    return !(ptr1 == ptr2);
  }

  /**
   * Pointer less-than comparison operator.  Returns `true` if and only if `ptr1.get() < ptr2.get()`.
   *
   * ### Performance ###
   * Roughly/spiritually similar to `operator==()`.
   *
   * @param ptr1
   *        Operand pointer.
   * @param ptr2
   *        Operand pointer.
   * @return See above.
   */
  friend bool operator<(Shm_pool_offset_ptr ptr1, Shm_pool_offset_ptr ptr2)
  {
    return ptr1.m_data.less_than(ptr2.m_data); // (Needs `friend` for real.)
  }

  /**
   * Pointer greater-than comparison operator.  Returns `true` if and only if `ptr1.get() > ptr2.get()`.
   *
   * ### Performance ###
   * Similar notes to `operator<()`'s.
   *
   * @param ptr1
   *        Operand pointer.
   * @param ptr2
   *        Operand pointer.
   * @return See above.
   */
  friend bool operator>(Shm_pool_offset_ptr ptr1, Shm_pool_offset_ptr ptr2)
  {
    return ptr1.m_data.greater_than(ptr2.m_data); // (Needs `friend` for real.)
  }

  /**
   * Equivalent to `!(ptr1 > ptr2)`.
   *
   * @param ptr1
   *        See above.
   * @param ptr2
   *        See above.
   * @return See above.
   */
  friend bool operator<=(Shm_pool_offset_ptr ptr1, Shm_pool_offset_ptr ptr2)
  {
    return !(ptr1 > ptr2);
  }

  /**
   * Equivalent to `!(ptr1 < ptr2)`.
   *
   * @param ptr1
   *        See above.
   * @param ptr2
   *        See above.
   * @return See above.
   */
  friend bool operator>=(Shm_pool_offset_ptr ptr1, Shm_pool_offset_ptr ptr2)
  {
    return !(ptr1 < ptr2);
  }

private:
  // Friends.

  /**
   * Every instantiation of this template is a friend, so that (at least) converting constructor(s) can
   * read/copy the source object's Shm_pool_offset_ptr::m_data.  Stylistically it makes sense in our case and does
   * not, subjectively speaking, represent an evil privacy violation.  (As for whether `m_data` can be used
   * unmodified/sans offset is a separate conversation.)
   */
  template<typename Pointed_type2, typename Repository_t2, typename Difference_type2, bool CAN_STORE_RAW_PTR2>
  friend class Shm_pool_offset_ptr;

  // Types.

  /// Short-hand for the concrete detail::Shm_pool_offset_ptr_data type we use.  It is independent of #Pointed_type.
  using Data = detail::Shm_pool_offset_ptr_data<Repository, S_CAN_STORE_RAW_PTR>;

  // Data.

  /**
   * Encapsulation of the actual fancy-pointer data and its core APIs/algorithms (without being constrained by
   * `*this`'s fancy-pointer concept API requirements).  For convenience, these core operations are:
   *   - fancy-ptr being able to represent: null; location in a registered SHM pool; and a raw non-null ptr
   *     (only if `S_CAN_STORE_RAW_PTR == true`);
   *   - fancy-ptr to raw `void*` conversion (fwd-lookup);
   *   - raw `void*` to fancy-ptr conversion (rev-lookup);
   *   - inc/decrement of fancy-ptr pointee location by N bytes;
   *   - equality, less-than, greater-than tests between two fancy-ptrs;
   *   - directional (signed) distance between two fancy-ptrs;
   *   - misc inspection (is-null, is-raw, etc.);
   *   - trivial (meaning ~same as copying raw ptr) fancy-ptr copy.
   */
  Data m_data;

  static_assert(std::is_signed_v<Difference_type>, "Pointer difference type must be signed.");
  static_assert(sizeof(typename Data::diff_t) >= sizeof(Difference_type),
                "Due to internal requirements the pointer difference type cannot exceed a certain "
                  "(reasonably generous) bit width.  This requirement could be relaxed, in which case a problem "
                  "would occur at run-time, but only if a sufficiently giant pointer difference is actually "
                  "involved at some point.");
  // (^-- A to-do in arena_lend_fwd.hpp = eliminating configurability of Difference_type and thus such assertions.)
}; // class Shm_pool_offset_ptr

// Template implementations.

/// Internally used macro; public API users should disregard (same deal as in struc/channel.hpp).
#define TEMPLATE_SHM_POOL_OFFSET_PTR \
  template<typename T, typename Repository_t, typename Difference_type, bool CAN_STORE_RAW_PTR>
/// Internally used macro; public API users should disregard (same deal as in struc/channel.hpp).
#define CLASS_SHM_POOL_OFFSET_PTR \
  Shm_pool_offset_ptr<T, Repository_t, Difference_type, CAN_STORE_RAW_PTR>

/* Some compilers in some build configs (at least gcc-15, optimizing, with debug info) issue a maybe-uninitialized
 * warning here, when we are heavily auto-inlined into certain Boost.Intrusive code (as used by node-based
 * Boost.Container containers).  It is a false positive: `p` is a by-value argument; and m_data is being
 * initialized, not read.  No change to our code -- including initializing m_data redundantly, at a (small) perf
 * cost -- makes the warning go away; so we're gonna #pragma away the warning.
 *
 * (As of this writing there is something similar in Flow's basic_blob.hpp, which was necessary even for some
 * older gcc versions.  At least in this one here, neither human nor machine has been able to come up with any
 * actual sense-making mechanism as to why gcc-15 (in that mode) warned here; there were theories, but experiments
 * disproved them.  It could presumably be figured out by tracing through compiler code, but let's not get crazy.) */
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wpragmas" // For older versions, where the following does not exist/cannot be disabled.
#pragma GCC diagnostic ignored "-Wunknown-warning-option" // (Similarly for clang.)
#pragma GCC diagnostic ignored "-Wmaybe-uninitialized"

TEMPLATE_SHM_POOL_OFFSET_PTR
CLASS_SHM_POOL_OFFSET_PTR::Shm_pool_offset_ptr(Pointer p) :
  m_data(p)
{
  // Nothing else.
}

#pragma GCC diagnostic pop

/* Doxygen (at least 1.9.4) has trouble with the SFINAE arg; this part of file produces no doc markup anyway so just
 * skip.  (Whole file is still shown in source browser if any, either way.) */
#ifndef IPC_DOXYGEN_ONLY

TEMPLATE_SHM_POOL_OFFSET_PTR
template<typename Src_pointed_type, bool SRC_CAN_STORE_RAW_PTR>
CLASS_SHM_POOL_OFFSET_PTR::Shm_pool_offset_ptr
  (Shm_pool_offset_ptr<Src_pointed_type, Repository_t, Difference_type, SRC_CAN_STORE_RAW_PTR> src,
   std::enable_if_t<std::is_convertible_v<Src_pointed_type*, Pointer>
                    && std::is_same_v<std::remove_cv_t<Src_pointed_type>,
                                      std::remove_cv_t<Pointed_type>>>*) :
  m_data(src.m_data) // Except for the (~illegal) case where CAN_STORE_RAW_PTR differs: this is just a bit copy.
{
  // Nothing else.
}

TEMPLATE_SHM_POOL_OFFSET_PTR
template<typename Src_pointed_type, bool SRC_CAN_STORE_RAW_PTR>
CLASS_SHM_POOL_OFFSET_PTR::Shm_pool_offset_ptr
  (const Shm_pool_offset_ptr<Src_pointed_type, Repository_t, Difference_type, SRC_CAN_STORE_RAW_PTR>& src,
   std::enable_if_t<std::is_convertible_v<Src_pointed_type*, Pointer>
                    && (!std::is_same_v<std::remove_cv_t<Src_pointed_type>,
                                        std::remove_cv_t<Pointed_type>>)>*) :
  Shm_pool_offset_ptr(static_cast<Pointer>(src.get()))
{
  // Nothing else.
}

#endif // IPC_DOXYGEN_ONLY

TEMPLATE_SHM_POOL_OFFSET_PTR
CLASS_SHM_POOL_OFFSET_PTR CLASS_SHM_POOL_OFFSET_PTR::pointer_to(Reference src) // Static.
{
  return Shm_pool_offset_ptr{&src};
}

TEMPLATE_SHM_POOL_OFFSET_PTR
typename CLASS_SHM_POOL_OFFSET_PTR::Pointer CLASS_SHM_POOL_OFFSET_PTR::get() const
{
  return static_cast<Pointer>(m_data.get());
}

TEMPLATE_SHM_POOL_OFFSET_PTR
typename CLASS_SHM_POOL_OFFSET_PTR::Pointer CLASS_SHM_POOL_OFFSET_PTR::operator->() const
{
  return get();
}

TEMPLATE_SHM_POOL_OFFSET_PTR
typename CLASS_SHM_POOL_OFFSET_PTR::Reference CLASS_SHM_POOL_OFFSET_PTR::operator*() const
{
  return *(get());
}

TEMPLATE_SHM_POOL_OFFSET_PTR
typename CLASS_SHM_POOL_OFFSET_PTR::Reference
  CLASS_SHM_POOL_OFFSET_PTR::operator[](Difference_type offset) const noexcept
{
  return get()[offset];
}

TEMPLATE_SHM_POOL_OFFSET_PTR
CLASS_SHM_POOL_OFFSET_PTR::operator bool() const
{
  return m_data.to_bool();
}

TEMPLATE_SHM_POOL_OFFSET_PTR
bool CLASS_SHM_POOL_OFFSET_PTR::operator!() const
{
  return !(operator bool());
}

TEMPLATE_SHM_POOL_OFFSET_PTR
bool CLASS_SHM_POOL_OFFSET_PTR::is_raw() const
{
  return m_data.is_raw();
}

TEMPLATE_SHM_POOL_OFFSET_PTR
bool CLASS_SHM_POOL_OFFSET_PTR::is_offset() const
{
  return (!is_raw()) && bool(*this);
}

TEMPLATE_SHM_POOL_OFFSET_PTR
CLASS_SHM_POOL_OFFSET_PTR& CLASS_SHM_POOL_OFFSET_PTR::operator+=(Difference_type offset)
{
  using diff_t = typename Data::diff_t;
  m_data.increment(static_cast<diff_t>(offset)
                   * static_cast<diff_t>(sizeof(Pointed_type)));
  return *this;
}

TEMPLATE_SHM_POOL_OFFSET_PTR
CLASS_SHM_POOL_OFFSET_PTR& CLASS_SHM_POOL_OFFSET_PTR::operator++()
{
  // Could just `+= 1`, but we're gonna assume the optimizer is pretty silly and optimize manually instead.
  using diff_t = typename Data::diff_t;
  m_data.increment(static_cast<diff_t>(sizeof(Pointed_type)));
  return *this;
}

TEMPLATE_SHM_POOL_OFFSET_PTR
CLASS_SHM_POOL_OFFSET_PTR CLASS_SHM_POOL_OFFSET_PTR::operator++(int)
{
  Shm_pool_offset_ptr tmp{*this};
  ++*this;
  return tmp;
}

TEMPLATE_SHM_POOL_OFFSET_PTR
CLASS_SHM_POOL_OFFSET_PTR& CLASS_SHM_POOL_OFFSET_PTR::operator-=(Difference_type offset)
{
  return operator+=(-offset);
}

TEMPLATE_SHM_POOL_OFFSET_PTR
CLASS_SHM_POOL_OFFSET_PTR& CLASS_SHM_POOL_OFFSET_PTR::operator--()
{
  // Could just `-= 1`, but we're gonna assume the optimizer is pretty silly and optimize manually instead.
  using diff_t = typename Data::diff_t;
  m_data.increment(-(static_cast<diff_t>(sizeof(Pointed_type))));
  return *this;
}

TEMPLATE_SHM_POOL_OFFSET_PTR
CLASS_SHM_POOL_OFFSET_PTR CLASS_SHM_POOL_OFFSET_PTR::operator--(int)
{
  Shm_pool_offset_ptr tmp{*this};
  --*this;
  return tmp;
}

#undef CLASS_SHM_POOL_OFFSET_PTR
#undef TEMPLATE_SHM_POOL_OFFSET_PTR

} // namespace ipc::shm::arena_lend
