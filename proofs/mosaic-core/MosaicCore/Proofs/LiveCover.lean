import MosaicCore.Proofs.EvalFrag

namespace MosaicCore

variable {live : List Var}

def EnvCover (c : Config) (σ : AState) (live : List Var) : Prop :=
  ∀ y ∈ live, ∀ a v, c.env.lookup y = some a → c.mem a = some v → Cover c v.refs (σ.loansOf y)

def EnvInjective (c : Config) : Prop :=
  ∀ x y a, c.env.lookup x = some a → c.env.lookup y = some a → x = y

theorem cover_overlap_loan {c : Config} (hinj : EnvInjective c) {H : List (Mode × Ref)}
    {loans : List Loan} (hc : Cover c H loans) {p : Place} {a : Addr}
    (ha : c.env.lookup p.root = some a) (access : Mode) {m : Mode} {r : Ref}
    (hm : (m, r) ∈ H) (hover : r.overlaps ⟨a, p.flatPath⟩ = true)
    (hmode : (access == Mode.exclusive || m == Mode.exclusive) = true) :
    ∃ l ∈ loans, Loc.overlaps ⟨Root.frame p.root, p.flatPath.map Step.toP⟩ l.loc = true ∧
      (access == Mode.exclusive || l.mode == Mode.exclusive) = true := by
  obtain ⟨l, hl, hlm, y, hly, hy⟩ := hc _ hm
  simp only [Ref.overlaps, Bool.and_eq_true, beq_iff_eq, Bool.or_eq_true] at hover
  obtain ⟨haddr, hpre⟩ := hover
  have hyx : y = p.root := hinj _ _ _ hy (by rw [haddr]; exact ha)
  subst hyx
  refine ⟨l, hl, ?_, ?_⟩
  · rw [hly]
    simp only [Loc.overlaps, Bool.and_eq_true, Bool.or_eq_true, beq_self_eq_true, true_and]
    rcases hpre with h | h
    · exact Or.inr (isPrefixOf_map Step.toP _ _ h)
    · exact Or.inl (isPrefixOf_map Step.toP _ _ h)
  · simp only [Bool.or_eq_true, beq_iff_eq] at hmode ⊢
    rcases hmode with h | h
    · exact Or.inl h
    · exact Or.inr (by rw [hlm]; exact h)

theorem liveRefs_no_conflict {c : Config} {σ : AState} (hinj : EnvInjective c)
    (hEC : EnvCover c σ live)
    (hres : (c.result.map Val.refs).getD [] = []) {H : List (Mode × Ref)} {held : List Loan}
    (hc : Cover c H held)
    {p : Place} {a : Addr} (ha : c.env.lookup p.root = some a) (access : Mode)
    (ex : Option Var) (later : List Var)
    (hlive : ∀ y ∈ c.ks.flatMap Task.vars ++ later, y ∈ live)
    (hfree : loansConflict σ live held access
      [⟨Root.frame p.root, p.flatPath.map Step.toP⟩] ex = false) :
    conflicts (c.liveRefs ex later ++ H) access ⟨a, p.flatPath⟩ = false := by
  by_cases hcon : conflicts (c.liveRefs ex later ++ H) access ⟨a, p.flatPath⟩ = true
  rotate_left
  · simpa using hcon
  exfalso
  simp only [conflicts, List.any_eq_true, Bool.and_eq_true, Bool.or_eq_true] at hcon
  obtain ⟨⟨m, r⟩, hmem, hover, hmode⟩ := hcon
  have hmode' : (access == Mode.exclusive || m == Mode.exclusive) = true := by
    simpa using hmode
  have hstatic : loansConflict σ live held access
      [⟨Root.frame p.root, p.flatPath.map Step.toP⟩] ex = true := by
    rcases List.mem_append.mp hmem with hmem | hmem
    · simp only [Config.liveRefs, hres, List.append_nil, List.mem_flatMap,
        List.mem_filter] at hmem
      obtain ⟨y, ⟨hy, hyex⟩, hyref⟩ := hmem
      cases hl : c.env.lookup y with
      | none => simp [hl] at hyref
      | some a0 =>
        cases hv : c.mem a0 with
        | none => simp [hl, hv] at hyref
        | some v =>
          simp only [hl, hv] at hyref
          have hy' : y ∈ live := hlive y (by simpa using hy)
          obtain ⟨l, hl', hov, hmd⟩ :=
            cover_overlap_loan hinj (hEC y hy' a0 v hl hv) ha access hyref hover hmode'
          have hne : (some y == ex) = false := by simpa using hyex
          simp only [loansConflict, List.any_eq_true, List.mem_append, List.mem_flatMap]
          refine ⟨l, Or.inl ⟨y, hy', ?_⟩, ?_⟩
          · simp [hne, hl']
          · simp [hov, hmd]
    · obtain ⟨l, hl', hov, hmd⟩ := cover_overlap_loan hinj hc ha access hmem hover hmode'
      simp only [loansConflict, List.any_eq_true, List.mem_append]
      refine ⟨l, Or.inr hl', ?_⟩
      simp [hov, hmd]
  rw [hfree] at hstatic
  simp at hstatic

theorem accessRef_flat_live {c : Config} {σ : AState} (hinj : EnvInjective c)
    (hEC : EnvCover c σ live)
    (hres : (c.result.map Val.refs).getD [] = []) {H : List (Mode × Ref)} {held : List Loan}
    (hc : Cover c H held)
    {p : Place} (hf : p.flat = true) {a : Addr} (ha : c.env.lookup p.root = some a)
    (access : Mode) (later : List Var)
    (hlive : ∀ y ∈ c.ks.flatMap Task.vars ++ later, y ∈ live)
    (hfree : loansConflict σ live held access
      [⟨Root.frame p.root, p.flatPath.map Step.toP⟩] none = false) :
    accessRef c later H access p = some ⟨a, p.flatPath⟩ := by
  have hno := liveRefs_no_conflict hinj hEC hres hc ha access none later hlive hfree
  simp [accessRef, resolve_flat c _ p hf, ha, hno, ensure]

end MosaicCore
