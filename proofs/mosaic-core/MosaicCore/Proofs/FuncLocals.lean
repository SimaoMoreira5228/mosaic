import MosaicCore.Proofs.FuncRet

namespace MosaicCore

theorem exitAll_append (g : List Loan) :
    ∀ (l1 l2 : List Var) (σ σ3 : AState), exitAll σ g (l1 ++ l2) = .ok σ3 →
      ∃ σ4, exitAll σ g l1 = .ok σ4 ∧ exitAll σ4 g l2 = .ok σ3
  | [], l2, σ, σ3, h => ⟨σ, by simp [exitAll, pure, Except.pure], by simpa using h⟩
  | x :: l1, l2, σ, σ3, h => by
    unfold exitAll at h
    simp only [List.cons_append, Except.bind_eq_ok'] at h
    obtain ⟨σ', hx, hr⟩ := h
    obtain ⟨σ4, h1, h2⟩ := exitAll_append g l1 l2 σ' σ3 hr
    refine ⟨σ4, ?_, h2⟩
    unfold exitAll
    simp only [Except.bind_eq_ok']
    exact ⟨σ', hx, h1⟩

theorem exitAll_single {g : List Loan} {σ σ3 : AState} {x : Var}
    (h : exitAll σ g [x] = .ok σ3) : exitVar σ [] g x = .ok σ3 := by
  unfold exitAll at h
  simp only [Except.bind_eq_ok'] at h
  obtain ⟨σ', hx, hr⟩ := h
  simp [exitAll, pure, Except.pure] at hr
  rw [← hr]
  exact hx

theorem bindLocals_cons_inv {sigs : List Sig} {LV : List Var} {x : Var} {e : Expr}
    {rest : List (Var × Expr)} {σ σ1 : AState}
    (h : bindLocals sigs LV ((x, e) :: rest) σ = .ok σ1) :
    (σ.lookup x).isNone = true ∧ ∃ t,
      checkExpr sigs σ ((rest.flatMap fun (_, e') => e'.vars) ++ LV) [] e = .ok t ∧
      bindLocals sigs LV rest ((x, ⟨t.ty, Init.avail, loansFor t.ty t.loans⟩) :: t.state) =
        .ok σ1 := by
  unfold bindLocals at h
  simp only [Except.bind_eq_ok', require_ok] at h
  obtain ⟨_, hn, t, ht, hr⟩ := h
  exact ⟨hn, t, ht, hr⟩

theorem run_locals (sigs : List Sig) (LV : List Var) (g : List Loan) :
    ∀ (locals : List (Var × Expr)) (σ σ1 : AState),
      bindLocals sigs LV locals σ = .ok σ1 → (∀ p ∈ locals, p.2.fragOK sigs = true) →
      ∀ (inner : Stmt) (σ2 σ3 : AState), RunSpecR sigs σ1 σ2 inner →
        exitAll σ2 g (locals.reverse.map Prod.fst) = .ok σ3 →
        RunSpecR sigs σ σ3 (locals.foldr (fun p acc => Stmt.letIn p.1 p.2 acc) inner)
  | [], σ, σ1, hbl, _, inner, σ2, σ3, hin, hex => by
    simp [bindLocals, pure, Except.pure] at hbl
    subst hbl
    simp [exitAll, pure, Except.pure] at hex
    subst hex
    simpa using hin
  | (x, e) :: rest, σ, σ1, hbl, hnb, inner, σ2, σ3, hin, hex => by
    obtain ⟨hnone, t, ht, hbl'⟩ := bindLocals_cons_inv hbl
    have hex' : exitAll σ2 g (rest.reverse.map Prod.fst ++ [x]) = .ok σ3 := by
      simpa using hex
    obtain ⟨σ4, h1, h2⟩ := exitAll_append g _ _ σ2 σ3 hex'
    have hrest := run_locals sigs LV g rest _ σ1 hbl' (fun p hp => hnb p (List.mem_cons_of_mem _ hp))
      inner σ2 σ4 hin h1
    simp only [List.foldr_cons]
    exact run_letInR sigs σ σ3 [] x e _ (hnb (x, e) (List.mem_cons_self ..)) t _ ht hnone σ4 hrest
      ⟨[], g, exitAll_single h2⟩

end MosaicCore
