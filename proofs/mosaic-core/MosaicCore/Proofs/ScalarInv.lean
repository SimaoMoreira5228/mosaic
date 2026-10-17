import MosaicCore.Proofs.StmtInv
import MosaicCore.Proofs.LiveCover

namespace MosaicCore

def Expr.scalar : Expr → Bool
  | .int _ => true
  | .copy (.var _) => true
  | .borrow .shared (.var _) => true
  | _ => false

def Stmt.scalar : Stmt → Bool
  | .skip => true
  | .seq first second => first.scalar && second.scalar
  | .letIn _ init body => init.scalar && body.scalar
  | .assign (.var _) value => value.scalar
  | .cond (.var _) thenBranch elseBranch => thenBranch.scalar && elseBranch.scalar
  | .repeatN _ body => body.scalar
  | _ => false

def ScalarFunc (f : Func) : Prop :=
  (∀ p ∈ f.params, p.2 = Ty.int) ∧ (∀ p ∈ f.locals, p.2.scalar = true) ∧
    f.body.scalar = true ∧ f.result.scalar = true

structure SInv (σ : AState) (live : List Var) (c : Config) : Prop where
  keys : σ.map Prod.fst = c.env.map Prod.fst
  nodup : (σ.map Prod.fst).Nodup
  addrs : (c.env.map Prod.snd).Nodup
  vals : ∀ y i a, σ.lookup y = some i → c.env.lookup y = some a →
    i.init = Init.avail ∧
      ((i.ty = Ty.int ∧ ∃ k, c.mem a = some (Val.int k)) ∨
        (i.ty = Ty.sharedRef Ty.int ∧ ∃ r, c.mem a = some (Val.sharedRef r)))
  cover : EnvCover c σ live
  cells : ∀ b, (c.mem b).isSome = true ↔ b ∈ c.env.map Prod.snd
  fresh : ∀ b, c.next ≤ b → c.mem b = none

theorem SInv.mono {σ : AState} {live live' : List Var} {c : Config} (h : SInv σ live c)
    (hl : ∀ y ∈ live', y ∈ live) : SInv σ live' c :=
  { h with cover := fun y hy => h.cover y (hl y hy) }

theorem SInv.withKs {σ : AState} {live : List Var} {c : Config} (h : SInv σ live c)
    (ks : List Task) : SInv σ live (c.withKs ks) :=
  ⟨h.keys, h.nodup, h.addrs, h.vals, h.cover, h.cells, h.fresh⟩

theorem lookup_mem_pairs {α β : Type} [BEq α] [LawfulBEq α] :
    ∀ (l : List (α × β)) (x : α) (b : β), l.lookup x = some b → (x, b) ∈ l
  | [], x, b, h => by simp [List.lookup] at h
  | (y, c) :: rest, x, b, h => by
    by_cases hxy : x = y
    · subst hxy
      simp [List.lookup] at h
      subst h
      simp
    · have hb : (x == y) = false := beq_false_of_ne hxy
      simp [List.lookup, hb] at h
      exact List.mem_cons_of_mem _ (lookup_mem_pairs rest x b h)

theorem lookup_none_of_not_key {α β : Type} [BEq α] [LawfulBEq α] :
    ∀ (l : List (α × β)) (x : α), x ∉ l.map Prod.fst → l.lookup x = none
  | [], x, _ => rfl
  | (y, c) :: rest, x, h => by
    simp only [List.map_cons, List.mem_cons, not_or] at h
    have hb : (x == y) = false := beq_false_of_ne h.1
    simp [List.lookup, hb, lookup_none_of_not_key rest x h.2]

theorem key_of_lookup {α β : Type} [BEq α] [LawfulBEq α] (l : List (α × β)) (x : α) (b : β)
    (h : l.lookup x = some b) : x ∈ l.map Prod.fst :=
  List.mem_map.mpr ⟨(x, b), lookup_mem_pairs l x b h, rfl⟩

theorem pair_eq_of_nodup {α β : Type} :
    ∀ (l : List (α × β)) {x y : α} {a : β}, (l.map Prod.snd).Nodup → (x, a) ∈ l → (y, a) ∈ l →
      x = y
  | [], x, y, a, _, h, _ => by simp at h
  | (z, d) :: rest, x, y, a, hn, hx, hy => by
    simp only [List.map_cons, List.nodup_cons] at hn
    simp only [List.mem_cons, Prod.mk.injEq] at hx hy
    rcases hx with ⟨rfl, rfl⟩ | hx <;> rcases hy with ⟨rfl, hy2⟩ | hy
    · rfl
    · exact absurd (List.mem_map.mpr ⟨_, hy, rfl⟩) hn.1
    · exact absurd (List.mem_map.mpr ⟨_, hx, rfl⟩) (by subst hy2; exact hn.1)
    · exact pair_eq_of_nodup rest hn.2 hx hy

theorem injective_of_nodup {c : Config} (h : (c.env.map Prod.snd).Nodup) : EnvInjective c := by
  intro x y a hx hy
  have h1 := lookup_mem_pairs c.env x a hx
  have h2 := lookup_mem_pairs c.env y a hy
  exact pair_eq_of_nodup c.env h h1 h2

theorem SInv.injective {σ : AState} {live : List Var} {c : Config} (h : SInv σ live c) :
    EnvInjective c :=
  injective_of_nodup h.addrs

theorem refs_shared_of_val {v : Val} (h : (∃ k, v = Val.int k) ∨ ∃ r, v = Val.sharedRef r) :
    ∀ x ∈ v.refs, x.1 = Mode.shared := by
  rcases h with ⟨k, rfl⟩ | ⟨r, rfl⟩
  · simp [Val.refs]
  · simp [Val.refs]

theorem lookup_some_of_key {α β : Type} [BEq α] [LawfulBEq α] :
    ∀ (l : List (α × β)) (x : α), x ∈ l.map Prod.fst → ∃ b, l.lookup x = some b
  | [], x, h => by simp at h
  | (y, c) :: rest, x, h => by
    by_cases hxy : x = y
    · subst hxy
      exact ⟨c, by simp [List.lookup]⟩
    · have hb : (x == y) = false := beq_false_of_ne hxy
      have h' : x ∈ rest.map Prod.fst := by simpa [hxy] using h
      obtain ⟨b, hb'⟩ := lookup_some_of_key rest x h'
      exact ⟨b, by simp [List.lookup, hb, hb']⟩

theorem SInv.info {σ : AState} {live : List Var} {c : Config} (h : SInv σ live c) {y : Var}
    {a : Addr} (hl : c.env.lookup y = some a) : ∃ i, σ.lookup y = some i := by
  apply lookup_some_of_key
  rw [h.keys]
  exact key_of_lookup _ _ _ hl

theorem SInv.addr {σ : AState} {live : List Var} {c : Config} (h : SInv σ live c) {y : Var}
    {i : VarInfo} (hl : σ.lookup y = some i) : ∃ a, c.env.lookup y = some a := by
  apply lookup_some_of_key
  rw [← h.keys]
  exact key_of_lookup _ _ _ hl

theorem SInv.cell_shared {σ : AState} {live : List Var} {c : Config} (h : SInv σ live c) {y : Var}
    {a : Addr} {v : Val} (hl : c.env.lookup y = some a) (hv : c.mem a = some v) :
    ∀ x ∈ v.refs, x.1 = Mode.shared := by
  obtain ⟨i, hi⟩ := h.info hl
  obtain ⟨_, hk⟩ := h.vals y i a hi hl
  apply refs_shared_of_val
  rcases hk with ⟨_, k, hk⟩ | ⟨_, r, hr⟩
  · rw [hv] at hk
    exact Or.inl ⟨k, Option.some.inj hk⟩
  · rw [hv] at hr
    exact Or.inr ⟨r, Option.some.inj hr⟩

theorem SInv.liveRefs_shared {σ : AState} {live : List Var} {c : Config} (h : SInv σ live c)
    (hres : c.result = none) (ex : Option Var) (later : List Var) :
    ∀ x ∈ c.liveRefs ex later, x.1 = Mode.shared := by
  intro x hx
  simp only [Config.liveRefs, hres, Option.map_none, Option.getD_none, List.append_nil,
    List.mem_flatMap, List.mem_filter] at hx
  obtain ⟨y, _, hy⟩ := hx
  cases hl : c.env.lookup y with
  | none => simp [hl] at hy
  | some a =>
    cases hv : c.mem a with
    | none => simp [hl, hv] at hy
    | some v =>
      simp only [hl, hv] at hy
      exact h.cell_shared hl hv x hy

theorem conflicts_shared_false {L : List (Mode × Ref)} (h : ∀ x ∈ L, x.1 = Mode.shared)
    (t : Ref) : conflicts L Mode.shared t = false := by
  cases hc : conflicts L Mode.shared t
  · rfl
  · exfalso
    simp only [conflicts, List.any_eq_true, Bool.and_eq_true, Bool.or_eq_true, beq_iff_eq] at hc
    obtain ⟨x, hx, _, hm⟩ := hc
    have := h x hx
    rcases hm with hm | hm <;> simp_all

theorem SInv.access_shared {σ : AState} {live : List Var} {c : Config} (h : SInv σ live c)
    (hres : c.result = none) {x : Var} {a : Addr} (hl : c.env.lookup x = some a)
    (later : List Var) {H : List (Mode × Ref)} (hH : ∀ y ∈ H, y.1 = Mode.shared) :
    accessRef c later H Mode.shared (.var x) = some ⟨a, []⟩ := by
  have hall : ∀ ex, ∀ y ∈ c.liveRefs ex later ++ H, y.1 = Mode.shared := by
    intro ex y hy
    rcases List.mem_append.mp hy with hy | hy
    · exact h.liveRefs_shared hres ex later y hy
    · exact hH y hy
  simp [accessRef, resolve, hl, conflicts_shared_false (hall _), ensure]

end MosaicCore
