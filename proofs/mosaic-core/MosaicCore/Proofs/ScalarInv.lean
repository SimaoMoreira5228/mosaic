import MosaicCore.Proofs.StmtInv
import MosaicCore.Proofs.LiveCover

namespace MosaicCore

def Expr.scalar : Expr → Bool
  | .int _ => true
  | .copy (.var _) => true
  | .copy (.deref (.var _)) => true
  | .borrow _ (.var _) => true
  | .borrow _ (.deref (.var _)) => true
  | _ => false

def Stmt.scalar : Stmt → Bool
  | .skip => true
  | .seq first second => first.scalar && second.scalar
  | .letIn _ init body => init.scalar && body.scalar
  | .assign (.var _) value => value.scalar
  | .assign (.deref (.var _)) value => value.scalar
  | .cond (.var _) thenBranch elseBranch => thenBranch.scalar && elseBranch.scalar
  | .repeatN _ body => body.scalar
  | _ => false

def ScalarFunc (f : Func) : Prop :=
  (∀ p ∈ f.params, p.2 = Ty.int) ∧ (∀ p ∈ f.locals, p.2.scalar = true) ∧
    f.body.scalar = true ∧ f.result.scalar = true

def Mode.refTy : Mode → Ty
  | .shared => Ty.sharedRef Ty.int
  | .exclusive => Ty.mutRef Ty.int

def CoverT (c : Config) (σ : AState) (H : List (Mode × Ref)) (loans : List Loan) : Prop :=
  ∀ h ∈ H, h.2.path = [] ∧ ∃ l ∈ loans, l.mode = h.1 ∧ ∃ z j, l.loc = ⟨Root.frame z, []⟩ ∧
    c.env.lookup z = some h.2.addr ∧ σ.lookup z = some j ∧ j.ty = Ty.int

def EnvCoverT (c : Config) (σ : AState) (live : List Var) : Prop :=
  ∀ y ∈ live, ∀ a v, c.env.lookup y = some a → c.mem a = some v →
    CoverT c σ v.refs (σ.loansOf y)

theorem CoverT.toCover {c : Config} {σ : AState} {H : List (Mode × Ref)} {loans : List Loan}
    (h : CoverT c σ H loans) : Cover c H loans := by
  intro hh hhm
  obtain ⟨hp, l, hl, hm, z, j, hz, hlk, _⟩ := h hh hhm
  exact ⟨l, hl, hm, z, by rw [hz, hp]; rfl, hlk⟩

theorem CoverT.nil (c : Config) (σ : AState) (loans : List Loan) : CoverT c σ [] loans := by
  intro h hh
  simp at hh

theorem CoverT.mono {c : Config} {σ : AState} {H : List (Mode × Ref)} {loans loans' : List Loan}
    (h : CoverT c σ H loans) (hs : ∀ l ∈ loans, l ∈ loans') : CoverT c σ H loans' := by
  intro hh hhm
  obtain ⟨hp, l, hl, hrest⟩ := h hh hhm
  exact ⟨hp, l, hs l hl, hrest⟩

theorem CoverT.transport {c c' : Config} {σ σ' : AState} {H : List (Mode × Ref)}
    {loans : List Loan} (h : CoverT c σ H loans)
    (he : ∀ z b, c.env.lookup z = some b → c'.env.lookup z = some b)
    (hσ : ∀ z j, σ.lookup z = some j → j.ty = Ty.int → ∃ j', σ'.lookup z = some j' ∧
      j'.ty = Ty.int) : CoverT c' σ' H loans := by
  intro hh hhm
  obtain ⟨hp, l, hl, hm, z, j, hz, hlk, hj, hjt⟩ := h hh hhm
  obtain ⟨j', hj', hjt'⟩ := hσ z j hj hjt
  exact ⟨hp, l, hl, hm, z, j', hz, he z _ hlk, hj', hjt'⟩

theorem CoverT.of_lookup {c c' : Config} {σ σ' : AState} {H : List (Mode × Ref)}
    {loans : List Loan} (h : CoverT c σ H loans)
    (he : ∀ z b, c.env.lookup z = some b → c'.env.lookup z = some b)
    (hs : ∀ z j, σ.lookup z = some j → σ'.lookup z = some j) :
    CoverT c' σ' H loans := by
  apply h.transport he
  intro z j hj hjt
  exact ⟨j, hs z j hj, hjt⟩

theorem EnvCoverT.toCover {c : Config} {σ : AState} {live : List Var}
    (h : EnvCoverT c σ live) : EnvCover c σ live :=
  fun y hy a v hl hv => (h y hy a v hl hv).toCover

structure SInv (σ : AState) (live : List Var) (c : Config) : Prop where
  keys : σ.map Prod.fst = c.env.map Prod.fst
  nodup : (σ.map Prod.fst).Nodup
  addrs : (c.env.map Prod.snd).Nodup
  vals : ∀ y i a, σ.lookup y = some i → c.env.lookup y = some a →
    i.init = Init.avail ∧
      ((i.ty = Ty.int ∧ ∃ k, c.mem a = some (Val.int k)) ∨
        ∃ (m : Mode) (r : Ref), i.ty = m.refTy ∧ c.mem a = some (m.handle r))
  cover : EnvCoverT c σ live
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

theorem SInv.mono_env {σ : AState} {live live' : List Var} {c : Config} (h : SInv σ live c)
    (hl : ∀ y ∈ live', y ∈ live ∨ y ∉ c.env.map Prod.fst) : SInv σ live' c := by
  refine ⟨h.keys, h.nodup, h.addrs, h.vals, ?_, h.cells, h.fresh⟩
  intro y hy a v hlk hv
  rcases hl y hy with hy' | hy'
  · exact h.cover y hy' a v hlk hv
  · exact absurd (key_of_lookup _ _ _ hlk) hy'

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

theorem SInv.addr {σ : AState} {live : List Var} {c : Config} (h : SInv σ live c) {y : Var}
    {i : VarInfo} (hl : σ.lookup y = some i) : ∃ a, c.env.lookup y = some a := by
  apply lookup_some_of_key
  rw [← h.keys]
  exact key_of_lookup _ _ _ hl

theorem SInv.info {σ : AState} {live : List Var} {c : Config} (h : SInv σ live c) {y : Var}
    {a : Addr} (hl : c.env.lookup y = some a) : ∃ i, σ.lookup y = some i := by
  apply lookup_some_of_key
  rw [h.keys]
  exact key_of_lookup _ _ _ hl

end MosaicCore
