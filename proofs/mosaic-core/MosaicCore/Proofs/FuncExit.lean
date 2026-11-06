import MosaicCore.Proofs.FuncLocals
import MosaicCore.Proofs.StartState

namespace MosaicCore

theorem bindLocals_keys (sigs : List Sig) (LV : List Var) :
    ∀ (locals : List (Var × Expr)) (σ σ1 : AState), bindLocals sigs LV locals σ = .ok σ1 →
      (∀ p ∈ locals, p.2.fragOK sigs = true) →
      σ1.map Prod.fst = locals.reverse.map Prod.fst ++ σ.map Prod.fst
  | [], σ, σ1, h, _ => by
    simp [bindLocals, pure, Except.pure] at h
    subst h; simp
  | (x, e) :: rest, σ, σ1, h, hnb => by
    obtain ⟨_, t, ht, hr⟩ := bindLocals_cons_inv h
    have hk := bindLocals_keys sigs LV rest _ σ1 hr (fun p hp => hnb p (List.mem_cons_of_mem _ hp))
    rw [hk]
    simp only [List.map_cons, List.reverse_cons, List.map_append]
    rw [expr_keys sigs e σ _ [] t ht (hnb (x, e) (List.mem_cons_self ..))]
    simp

theorem exits_run (sigs : List Sig) (g : List Loan) :
    ∀ (env : List (Var × Addr)) (σ σfin : AState) (c : Config) (fl : Cnt),
      Inv σ c fl → c.env = env → (c.result.map Val.refs).getD [] = [] →
      exitAll σ g (σ.map Prod.fst) = .ok σfin →
      ∃ c', Reaches sigs (c.withKs (env.map fun p => Task.exitScope p.2)) (c'.withKs []) ∧
        Inv σfin c' fl ∧ c'.env = [] ∧ c'.result = c.result ∧ c'.defers = c.defers ∧
        ∀ b, 0 < fl b → c'.mem b = c.mem b
  | [], σ, σfin, c, fl, hI, henv, hres, hex => by
    obtain ⟨e, hE, hN, hA⟩ := hI
    rw [henv] at hE
    cases hE with
    | nil =>
      simp [exitAll, pure, Except.pure] at hex
      subst hex
      refine ⟨c, ?_, ⟨0, EnvOK.nil.frame (fun _ _ => rfl) |> fun h => by rw [henv]; exact h, hN, hA⟩,
        henv, rfl, rfl, fun _ _ => rfl⟩
      · simpa using Reaches.refl (c.withKs [])
  | (x, a) :: env0, σ, σfin, c, fl, hI, henv, hres, hex => by
    obtain ⟨i, σ0, rfl⟩ := hI.cons_shape henv
    have hN : NodupKeys ((x, i) :: σ0) := hI.choose_spec.2.1
    simp only [List.map_cons] at hex
    unfold exitAll at hex
    simp only [Except.bind_eq_ok'] at hex
    obtain ⟨σ', hx, hr⟩ := hex
    obtain ⟨info, hl, hlin, rfl⟩ := exitVar_inv hx
    simp only [List.lookup, beq_self_eq_true] at hl
    have hl' : info = i := by simpa using hl.symm
    subst hl'
    rw [filter_head hN] at hr
    obtain ⟨c1, hr1, hI1, he1, hres1, hde1, hfr1⟩ :=
      exit_scope sigs c (env0.map fun p => Task.exitScope p.2) x a info σ0 env0 fl hI henv hres hlin
    obtain ⟨c2, hr2, hI2, he2, hres2, hde2, hfr2⟩ := exits_run sigs g env0 σ0 σfin c1 fl hI1 he1
      (by rw [hres1]; exact hres) hr
    refine ⟨c2, ?_, hI2, he2, by rw [hres2, hres1], by rw [hde2, hde1], fun b hb => by rw [hfr2 b hb, hfr1 b hb]⟩
    simpa [List.map_cons] using Reaches.trans hr1 hr2

theorem exits_run_all (sigs : List Sig) :
    ∀ (env : List (Var × Addr)) (σ : AState) (c : Config) (fl : Cnt),
      Inv σ c fl → c.env = env → σ.map Prod.fst = env.map Prod.fst →
      (c.result.map Val.refs).getD [] = [] →
      ∃ c', Reaches sigs (c.withKs (env.map fun p => Task.exitScope p.2)) (c'.withKs []) ∧
        Inv [] c' fl ∧ c'.env = [] ∧ c'.result = c.result ∧ c'.defers = c.defers ∧
        ∀ b, 0 < fl b → c'.mem b = c.mem b
  | [], σ, c, fl, hI, henv, hkeys, hres => by
    have hσ : σ = [] := by
      cases σ with
      | nil => rfl
      | cons e rest => simp at hkeys
    subst hσ
    refine ⟨c, Reaches.refl _, hI, henv, rfl, rfl, fun _ _ => rfl⟩
  | (x, a) :: env0, σ, c, fl, hI, henv, hkeys, hres => by
    cases σ with
    | nil => simp at hkeys
    | cons e σ0 =>
      obtain ⟨y, info⟩ := e
      simp only [List.map_cons, List.cons.injEq] at hkeys
      obtain ⟨hyx, hkeys0⟩ := hkeys
      subst hyx
      obtain ⟨c1, hr1, hI1, he1, hres1, hde1, hfr1⟩ :=
        exit_scope_any sigs c (env0.map fun p => Task.exitScope p.2) y a info σ0 env0 fl
          hI henv hres
      have hres1nil : (c1.result.map Val.refs).getD [] = [] := by rw [hres1]; exact hres
      obtain ⟨c2, hr2, hI2, he2, hres2, hde2, hfr2⟩ :=
        exits_run_all sigs env0 σ0 c1 fl hI1 he1 hkeys0 hres1nil
      refine ⟨c2, ?_, hI2, he2, by rw [hres2, hres1], by rw [hde2, hde1], fun b hb => ?_⟩
      · simpa [List.map_cons] using Reaches.trans hr1 hr2
      · rw [hfr2 b hb, hfr1 b hb]

end MosaicCore
