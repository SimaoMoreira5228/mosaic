import MosaicCore.Proofs.TryTail
import MosaicCore.Proofs.TryDefer
import MosaicCore.Proofs.Safety

namespace MosaicCore

def TryFunc (sigs : List Sig) (f : Func) : Prop := TryArgBorrowFree sigs f

theorem func_runs_try (sigs : List Sig) (f : Func) (htf : TryFunc sigs f)
    (hc : checkFunc sigs f = .ok ()) :
    ∃ c fl, Reaches sigs f.start.config c ∧ c.ks = [] ∧ Inv [] c fl ∧ ResOwn c fl := by
  obtain ⟨hpar, hloc, hbody, hres⟩ := htf
  unfold checkFunc at hc
  simp only [Except.bind_eq_ok', require_ok] at hc
  obtain ⟨σ0, h0, σ1, h1, σ2, h2, r, h3, _, _, σfin, hex, _⟩ := hc
  have hpf : f.params.foldlM bindParam [] = .ok σ0 := h0
  obtain ⟨e0, hE0, hN0, hA0⟩ := start_params f.params hpar [] [] ⟨fun _ => none, 0, []⟩ 0 σ0
    EnvOK.nil (by simp [NodupKeys]) (by simpa [Builder.cfg] using empty_acct) hpf
  rcases hstart : bindStartParams f.params ⟨fun _ => none, 0, []⟩ [] with ⟨b0, env0⟩
  rw [hstart] at hE0 hA0
  simp only at hE0 hA0
  let c0 : Config := f.start.config
  have hc0 : c0 = { b0.cfg env0 with ks := Task.run f.toStmt :: env0.map fun p => Task.exitScope p.2 } := by
    simp [c0, Func.start, hstart, Builder.cfg]
  have hI0 : Inv σ0 (b0.cfg env0) 0 := ⟨e0, hE0, hN0, hA0.congr (Cnt.ext fun y => by simp)⟩
  have hk1 := bindLocals_keys sigs _ f.locals σ0 σ1 h1
    (fun p hp => Expr.fragOK_of_noBorrow sigs p.2 (hloc p hp))
  have hk2 := stmt_keys_try sigs f.body σ1 _ σ2 h2 hbody
  have hk3 := expr_keys sigs f.result σ2 [] [] r h3
    (Expr.fragOK_of_noBorrow sigs f.result hres)
  have hsplit : exitAll r.state r.loans (f.locals.reverse.map Prod.fst ++ σ0.map Prod.fst) =
      .ok σfin := by
    rw [← hk1, ← hk2, ← hk3]
    exact hex
  obtain ⟨σ3, hex1, hex2⟩ := exitAll_append r.loans _ _ r.state σfin hsplit
  have hBodyRun : RunSpecT sigs σ1 σ2 f.body := run_try sigs f.body σ1 _ σ2 h2 hbody
  have hRetRun : RunSpecTR sigs σ2 r.state (.ret f.result) := by
    intro c rest hI hnone hdef
    exact Or.inl (run_ret sigs σ2 f.result r
      (Expr.fragOK_of_noBorrow sigs f.result hres) h3 c rest hI hnone)
  have hInner : RunSpecTR sigs σ1 r.state (.seq f.body (.ret f.result)) :=
    run_seq_tr sigs σ1 σ2 r.state f.body (.ret f.result) hBodyRun hRetRun
  have hlocs := run_locals_tr sigs (f.body.vars ++ f.result.vars) r.loans f.locals σ0 σ1 h1
    (fun p hp => Expr.fragOK_of_noBorrow sigs p.2 (hloc p hp))
    (.seq f.body (.ret f.result)) r.state σ3 hInner hex1
  rcases hlocs (b0.cfg env0) (env0.map fun p => Task.exitScope p.2) hI0 rfl rfl with
    ⟨ca, fla, hra, hIa, hea, howna, hdea⟩ |
    ⟨cR, hrR, hIR, heR, hdefR, hksR, vR, tR, hvR, hownR⟩
  · have hresa : (ca.result.map Val.refs).getD [] = [] := by
      obtain ⟨v, t, hv, ho⟩ := howna
      rw [hv]
      exact Owns.refs ho
    have hka : σ3.map Prod.fst = σ0.map Prod.fst := by
      obtain ⟨ea, hEa, _, _⟩ := hIa
      obtain ⟨e0', hE0', _, _⟩ := hI0
      rw [hEa.keys, hE0'.keys, hea]
    obtain ⟨cz, hrz, hIz, hez, hresz, hdez, hfrz⟩ := exits_run sigs r.loans env0 σ3 σfin ca fla
      hIa (by rw [hea]; rfl) hresa (by rw [hka]; exact hex2)
    have hIz' : Inv [] cz fla := by
      obtain ⟨ez, hEz, hNz, hAz⟩ := hIz
      have hk := hEz.keys
      rw [hez] at hk
      have hnil : σfin = [] := by simpa using hk
      subst hnil
      exact ⟨ez, hEz, hNz, hAz⟩
    refine ⟨cz.withKs [], fla, ?_, rfl, Inv.withKs hIz' [], ?_⟩
    · show Reaches sigs f.start.config _
      show Reaches sigs c0 _
      rw [hc0]
      exact Reaches.trans hra hrz
    · obtain ⟨v, t, hv, ho⟩ := howna
      exact ⟨v, t, by simpa [Config.withKs, hresz] using hv,
        Owns.frame ho (fun b hb => hfrz b hb)⟩
  · exact ⟨cR, 0, by
      show Reaches sigs f.start.config cR
      show Reaches sigs c0 cR
      rw [hc0]
      exact hrR, hksR, hIR, ⟨vR, tR, hvR, hownR⟩⟩

theorem safety_try (sigs : List Sig) (f : Func) (htf : TryFunc sigs f)
    (hc : checkFunc sigs f = .ok ()) :
    ∀ fuel, match run sigs fuel f.start.config with
      | .stuck _ => False
      | _ => True := by
  intro fuel
  obtain ⟨c, fl, hr, hk, _, _⟩ := func_runs_try sigs f htf hc
  have := Reaches.run_not_stuck hr hk fuel
  revert this
  cases run sigs fuel f.start.config <;> simp

theorem no_leaks_try (sigs : List Sig) (f : Func) (htf : TryFunc sigs f)
    (hc : checkFunc sigs f = .ok ()) (fuel : Nat) (d : Config)
    (hd : run sigs fuel f.start.config = .finished d) :
    ∃ v t n, d.result = some v ∧ Owns d.mem t v n ∧
      ∀ a, (d.mem a).isSome = true ↔ n a = 1 := by
  obtain ⟨c, fl, hr, hk, hI, hown⟩ := func_runs_try sigs f htf hc
  have := Reaches.run_not_stuck hr hk fuel
  rw [hd] at this
  simp only at this
  subst this
  obtain ⟨e, hE, _, hA⟩ := hI
  have he := hE.empty_total
  subst he
  obtain ⟨v, t, hv, ho⟩ := hown
  exact ⟨v, t, fl, hv, ho, fun a => by simpa using hA.iff a⟩

theorem safety_program_try (p : Program) (hp : check p = true)
    (htf : ∀ f ∈ p.funcs, TryFunc p.sigs f) :
    ∀ f ∈ p.funcs, ∀ fuel, match run p.sigs fuel f.start.config with
      | .stuck _ => False
      | _ => True := by
  intro f hf
  have hres : checkResult p = .ok () := by
    unfold check at hp
    cases h : checkResult p with
    | error e => simp [h] at hp
    | ok u => rfl
  unfold checkResult at hres
  have key : ∀ (l : List Func), l.forM (checkFunc p.sigs) = .ok () →
      ∀ g ∈ l, checkFunc p.sigs g = .ok () := by
    intro l
    induction l with
    | nil => intro _ g hg; simp at hg
    | cons x xs ih =>
      intro h g hg
      simp only [List.forM, Except.bind_eq_ok'] at h
      obtain ⟨u, hx, hxs⟩ := h
      rcases List.mem_cons.mp hg with rfl | hg
      · cases u; exact hx
      · exact ih hxs g hg
  exact safety_try p.sigs f (htf f hf) (key p.funcs hres f hf)

end MosaicCore
